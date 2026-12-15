#include "io/FileExporter.h"
#include "audio/AudioEffect.h"
#include "audio/Instrument.h"
#include "audio/WavReader.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <memory>

namespace tabgroove {

namespace {

struct OfflineTrackRig {
    std::unique_ptr<Instrument> instrument;
    std::vector<std::unique_ptr<AudioEffect>> effects;
    float panL = 0.707f;
    float panR = 0.707f;
    bool audible = true;
    float volume = 0.8f;
};

float panForTrack(InstrumentKind kind, size_t trackIndex) {
    if (kind == InstrumentKind::ElectricBass || kind == InstrumentKind::DrumKit) {
        return 0.0f;
    }
    return (trackIndex % 2 == 0) ? -0.18f : 0.18f;
    //贝斯和鼓居中，多把吉他稍微往左右错开一点
}

}

////////////离线渲染整首歌

std::vector<float> renderSongToStereoPcm(const SongSnapshot& song, uint32_t sampleRate) {
    const uint32_t sr = std::max<uint32_t>(8000, sampleRate);
    const int bpm = std::clamp(song.bpm, 40, 240);
    const int slotsPerBar = std::max(1, song.slotsPerBar);
    const int measureCount = std::max(1, song.measureCount);
    const int totalSlots = measureCount * slotsPerBar;

    const double samplesPerSlot = (15.0 / static_cast<double>(bpm)) * static_cast<double>(sr);
    //一拍4个十六分槽，所以每槽秒数是60/(bpm*4)也就是15/bpm
    const size_t bodyFrames = static_cast<size_t>(std::ceil(samplesPerSlot * totalSlots));
    const size_t tailFrames = static_cast<size_t>(sr);
    //结尾多留1秒让最后一下镲片和延音自然散完
    const size_t totalFrames = bodyFrames + tailFrames;

    bool anySolo = false;
    for (const auto& t : song.tracks) {
        if (t.soloed) {
            anySolo = true;
            break;
        }
    }
    //只要有任意一条轨开了独奏，就只放开了独奏的轨，独奏优先级高于静音

    std::vector<OfflineTrackRig> rigs;
    rigs.reserve(song.tracks.size());
    for (size_t i = 0; i < song.tracks.size(); ++i) {
        const auto& t = song.tracks[i];
        OfflineTrackRig rig;
        rig.instrument = createInstrument(t.kind, sr);
        rig.effects = createDefaultEffectChain(sr);
        for (auto& fx : rig.effects) {
            switch (fx->kind()) {
                case EffectKind::Overdrive: fx->setEnabled(t.overdriveEnabled); break;
                case EffectKind::Delay:     fx->setEnabled(t.delayEnabled); break;
                case EffectKind::LowPass:   fx->setEnabled(t.lowPassEnabled); break;
            }
        }
        const float pan = panForTrack(t.kind, i);
        const float angle = (pan + 1.0f) * 0.25f * 3.14159265358979323846f;
        rig.panL = std::cos(angle);
        rig.panR = std::sin(angle);
        //等功率声像，左右声道平方和始终是1，不会偏一边声音变小
        rig.audible = anySolo ? t.soloed : !t.muted;
        rig.volume = std::clamp(t.volume, 0.0f, 1.0f);
        rigs.push_back(std::move(rig));
    }

    std::vector<float> interleaved(totalFrames * 2, 0.0f);
    int nextSlot = 0;

    for (size_t frame = 0; frame < totalFrames; ++frame) {
        while (nextSlot < totalSlots &&
               static_cast<double>(frame) >= static_cast<double>(nextSlot) * samplesPerSlot) {
            const int measureIdx = nextSlot / slotsPerBar;
            const int slotIdx = nextSlot % slotsPerBar;

            for (size_t ti = 0; ti < song.tracks.size(); ++ti) {
                const auto& t = song.tracks[ti];
                auto& rig = rigs[ti];
                if (!rig.audible) continue;

                if (t.kind == InstrumentKind::DrumKit) {
                    if (measureIdx < static_cast<int>(t.drumMeasures.size())) {
                        const auto& slotHits = t.drumMeasures[static_cast<size_t>(measureIdx)].slotHits;
                        if (slotIdx < static_cast<int>(slotHits.size())) {
                            for (const auto& hit : slotHits[static_cast<size_t>(slotIdx)]) {
                                rig.instrument->triggerDrumHit(hit.piece, hit.velocity);
                            }
                        }
                    }
                } else {
                    if (measureIdx < static_cast<int>(t.stringMeasures.size())) {
                        const auto& notesGrid = t.stringMeasures[static_cast<size_t>(measureIdx)].notes;
                        for (int sIdx = 0; sIdx < t.stringCount &&
                                           sIdx < static_cast<int>(notesGrid.size()) &&
                                           sIdx < static_cast<int>(t.tuningMidi.size()); ++sIdx) {
                            const auto& row = notesGrid[static_cast<size_t>(sIdx)];
                            if (slotIdx < static_cast<int>(row.size())) {
                                const auto& n = row[static_cast<size_t>(slotIdx)];
                                if (n.fret >= 0) {
                                    const int midi = t.tuningMidi[static_cast<size_t>(sIdx)] + n.fret;
                                    //音高就是空弦音加上按的品位
                                    const int durSamples = static_cast<int>(
                                        std::max(1, n.durationSteps) * samplesPerSlot);
                                    rig.instrument->triggerStringNote(midi, durSamples, n.articulation, sIdx);
                                }
                            }
                        }
                    }
                }
            }
            ++nextSlot;
        }

        float mixL = 0.0f;
        float mixR = 0.0f;
        for (auto& rig : rigs) {
            if (!rig.audible) continue;
            float sample = rig.instrument->renderSample();
            for (auto& fx : rig.effects) {
                sample = fx->processSample(sample);
            }
            sample *= rig.volume;
            mixL += sample * rig.panL;
            mixR += sample * rig.panR;
        }

        if (!std::isfinite(mixL)) mixL = 0.0f;
        if (!std::isfinite(mixR)) mixR = 0.0f;
        interleaved[frame * 2]     = std::tanh(mixL * 0.92f);
        interleaved[frame * 2 + 1] = std::tanh(mixR * 0.92f);
        //防异常值和软限幅，避免多轨叠加过载爆音
    }

    return interleaved;
}

/////////////导出wav文件

Result exportSongToWav(const SongSnapshot& song, const std::string& utf8Path, uint32_t sampleRate) {
    std::ofstream out(toFsPath(utf8Path), std::ios::binary);
    if (!out.is_open()) {
        return {false, "无法导出 WAV 文件，请检查路径与写入权限：" + utf8Path};
    }

    const uint32_t sr = std::max<uint32_t>(8000, sampleRate);
    const std::vector<float> pcm = renderSongToStereoPcm(song, sr);

    const uint16_t channels = 2;
    const uint16_t bitsPerSample = 16;
    const uint32_t numFrames = static_cast<uint32_t>(pcm.size() / channels);
    const uint32_t dataBytes = numFrames * channels * (bitsPerSample / 8);
    const uint32_t riffSize = 36 + dataBytes;
    const uint32_t byteRate = sr * channels * (bitsPerSample / 8);
    const uint16_t blockAlign = channels * (bitsPerSample / 8);

    auto writeU32 = [&](uint32_t v) { out.write(reinterpret_cast<const char*>(&v), 4); };
    auto writeU16 = [&](uint16_t v) { out.write(reinterpret_cast<const char*>(&v), 2); };

    out.write("RIFF", 4);
    writeU32(riffSize);
    out.write("WAVEfmt ", 8);
    writeU32(16);
    writeU16(1);
    writeU16(channels);
    writeU32(sr);
    writeU32(byteRate);
    writeU16(blockAlign);
    writeU16(bitsPerSample);
    out.write("data", 4);
    writeU32(dataBytes);
    //拼出标准的44字节wav文件头，格式1代表未压缩pcm

    std::vector<int16_t> s16(pcm.size());
    for (size_t i = 0; i < pcm.size(); ++i) {
        const float clamped = std::clamp(pcm[i], -1.0f, 1.0f);
        s16[i] = static_cast<int16_t>(std::lrint(clamped * 32767.0f));
        //浮点缩放到16位有符号整数
    }
    out.write(reinterpret_cast<const char*>(s16.data()),
              static_cast<std::streamsize>(s16.size() * sizeof(int16_t)));

    if (!out.good()) {
        return {false, "写入 WAV 数据时发生磁盘错误：" + utf8Path};
    }
    return {true, ""};
}

///////////////导出midi文件

namespace {

struct MidiEvent {
    uint32_t tick = 0;
    uint8_t order = 0;
    //同tick下先排关音再排开音，防止同音连续触发被吞掉
    std::vector<uint8_t> bytes;
};

void appendBe16(std::vector<uint8_t>& buf, uint16_t v) {
    buf.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
    buf.push_back(static_cast<uint8_t>(v & 0xFF));
    //midi规定大端序，高字节写前面
}

void appendBe32(std::vector<uint8_t>& buf, uint32_t v) {
    buf.push_back(static_cast<uint8_t>((v >> 24) & 0xFF));
    buf.push_back(static_cast<uint8_t>((v >> 16) & 0xFF));
    buf.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
    buf.push_back(static_cast<uint8_t>(v & 0xFF));
}

void appendVlq(std::vector<uint8_t>& buf, uint32_t value) {
    uint8_t tmp[5];
    int count = 0;
    tmp[count++] = static_cast<uint8_t>(value & 0x7F);
    while ((value >>= 7) > 0) {
        tmp[count++] = static_cast<uint8_t>((value & 0x7F) | 0x80);
    }
    for (int i = count - 1; i >= 0; --i) {
        buf.push_back(tmp[i]);
    }
    //midi变长整数编码，用来写两个事件之间的时间差
}

void appendMetaText(std::vector<uint8_t>& trackData, uint8_t metaType, const std::string& text) {
    appendVlq(trackData, 0);
    trackData.push_back(0xFF);
    trackData.push_back(metaType);
    appendVlq(trackData, static_cast<uint32_t>(text.size()));
    trackData.insert(trackData.end(), text.begin(), text.end());
}

void writeTrackChunk(std::ofstream& out, const std::vector<uint8_t>& trackData) {
    out.write("MTrk", 4);
    std::vector<uint8_t> lenBytes;
    appendBe32(lenBytes, static_cast<uint32_t>(trackData.size()));
    out.write(reinterpret_cast<const char*>(lenBytes.data()), 4);
    out.write(reinterpret_cast<const char*>(trackData.data()),
              static_cast<std::streamsize>(trackData.size()));
}

uint8_t gmProgramForTrack(const TrackSnapshot& track) {
    switch (track.kind) {
        case InstrumentKind::AcousticGuitar: return 25;
        case InstrumentKind::ElectricGuitar: return track.overdriveEnabled ? 29 : 27;
        case InstrumentKind::ElectricBass:   return 33;
        case InstrumentKind::DrumKit:        return 0;
    }
    return 27;
    //对应gm音色表：25钢弦木吉他、29过载电吉他、27清音电吉他、33指弹贝斯
}

uint8_t gmDrumPitch(DrumPiece piece) {
    switch (piece) {
        case DrumPiece::Kick:        return 36;
        case DrumPiece::Snare:       return 38;
        case DrumPiece::ClosedHiHat: return 42;
        case DrumPiece::FloorTom:    return 43;
        case DrumPiece::OpenHiHat:   return 46;
        case DrumPiece::HighTom:     return 48;
        case DrumPiece::Crash:       return 49;
        case DrumPiece::Ride:        return 51;
    }
    return 36;
    //按gm打击乐标准映射键位，这样Guitar Pro打开才能自动认出每个鼓件
}

uint8_t drumVelocityToMidi(VelocityLevel vel) {
    switch (vel) {
        case VelocityLevel::Ghost:  return 45;
        case VelocityLevel::Normal: return 95;
        case VelocityLevel::Accent: return 120;
    }
    return 95;
}

}

Result exportSongToMidi(const SongSnapshot& song, const std::string& utf8Path) {
    std::ofstream out(toFsPath(utf8Path), std::ios::binary);
    if (!out.is_open()) {
        return {false, "无法导出 MIDI 文件，请检查路径与写入权限：" + utf8Path};
    }

    constexpr uint16_t kPpq = 480;
    constexpr uint32_t kTicksPerSlot = kPpq / 4;
    //一拍480tick，一个十六分音符槽正好120tick
    const uint16_t numTracks = static_cast<uint16_t>(1 + song.tracks.size());

    std::vector<uint8_t> header;
    header.insert(header.end(), {'M', 'T', 'h', 'd'});
    appendBe32(header, 6);
    appendBe16(header, 1);
    appendBe16(header, numTracks);
    appendBe16(header, kPpq);
    out.write(reinterpret_cast<const char*>(header.data()),
              static_cast<std::streamsize>(header.size()));
    //写midi头，format 1表示多轨同步，总轨数是1条速度和拍号轨加N条乐器轨

    {
        std::vector<uint8_t> metaTrack;
        appendMetaText(metaTrack, 0x03, song.title);

        const uint8_t beats = static_cast<uint8_t>((song.beatsPerBar == 3) ? 3 : 4);
        appendVlq(metaTrack, 0);
        metaTrack.insert(metaTrack.end(), {0xFF, 0x58, 0x04, beats, 0x02, 0x18, 0x08});

        const int bpm = std::clamp(song.bpm, 40, 240);
        const uint32_t usPerQuarter = static_cast<uint32_t>(60000000 / bpm);
        appendVlq(metaTrack, 0);
        metaTrack.push_back(0xFF);
        metaTrack.push_back(0x51);
        metaTrack.push_back(0x03);
        metaTrack.push_back(static_cast<uint8_t>((usPerQuarter >> 16) & 0xFF));
        metaTrack.push_back(static_cast<uint8_t>((usPerQuarter >> 8) & 0xFF));
        metaTrack.push_back(static_cast<uint8_t>(usPerQuarter & 0xFF));
        //第0轨专门放曲名、拍号和速度

        metaTrack.insert(metaTrack.end(), {0x00, 0xFF, 0x2F, 0x00});
        writeTrackChunk(out, metaTrack);
    }

    uint8_t nextMelodicChannel = 0;
    const int slotsPerBar = std::max(1, song.slotsPerBar);

    for (const auto& t : song.tracks) {
        uint8_t ch = 9;
        //鼓轨固定分配到下标9也就是第10通道，其他乐器跳过9号通道
        if (t.kind != InstrumentKind::DrumKit) {
            if (nextMelodicChannel == 9) ++nextMelodicChannel;
            ch = static_cast<uint8_t>(nextMelodicChannel % 16);
            if (ch == 9) ch = 0;
            ++nextMelodicChannel;
        }

        std::vector<uint8_t> trackData;
        appendMetaText(trackData, 0x03, t.name);

        if (t.kind != InstrumentKind::DrumKit) {
            appendVlq(trackData, 0);
            trackData.push_back(static_cast<uint8_t>(0xC0 | ch));
            trackData.push_back(gmProgramForTrack(t));
        }

        const uint8_t volCc = static_cast<uint8_t>(
            std::clamp(static_cast<int>(std::lrint(t.volume * 127.0f)), 0, 127));
        appendVlq(trackData, 0);
        trackData.push_back(static_cast<uint8_t>(0xB0 | ch));
        trackData.push_back(0x07);
        trackData.push_back(volCc);

        std::vector<MidiEvent> events;
        if (t.kind == InstrumentKind::DrumKit) {
            for (size_t m = 0; m < t.drumMeasures.size(); ++m) {
                const auto& slotHits = t.drumMeasures[m].slotHits;
                for (size_t s = 0; s < slotHits.size(); ++s) {
                    const uint32_t startTick = static_cast<uint32_t>(
                        (static_cast<int>(m) * slotsPerBar + static_cast<int>(s)) * static_cast<int>(kTicksPerSlot));
                    for (const auto& hit : slotHits[s]) {
                        const uint8_t pitch = gmDrumPitch(hit.piece);
                        const uint8_t vel = drumVelocityToMidi(hit.velocity);
                        events.push_back({startTick, 2, {static_cast<uint8_t>(0x90 | ch), pitch, vel}});
                        events.push_back({startTick + (kTicksPerSlot / 2), 0, {static_cast<uint8_t>(0x80 | ch), pitch, 0}});
                    }
                }
            }
        } else {
            for (size_t m = 0; m < t.stringMeasures.size(); ++m) {
                const auto& notesGrid = t.stringMeasures[m].notes;
                for (size_t sIdx = 0; sIdx < notesGrid.size() && sIdx < t.tuningMidi.size(); ++sIdx) {
                    const auto& row = notesGrid[sIdx];
                    for (size_t slot = 0; slot < row.size(); ++slot) {
                        const auto& n = row[slot];
                        if (n.fret < 0) continue;
                        const uint8_t pitch = static_cast<uint8_t>(
                            std::clamp(t.tuningMidi[sIdx] + n.fret, 0, 127));
                        const uint32_t startTick = static_cast<uint32_t>(
                            (static_cast<int>(m) * slotsPerBar + static_cast<int>(slot)) * static_cast<int>(kTicksPerSlot));
                        uint32_t durTicks = static_cast<uint32_t>(std::max(1, n.durationSteps)) * kTicksPerSlot;
                        uint8_t vel = 100;
                        if (n.articulation == Articulation::PalmMute) {
                            durTicks = std::max<uint32_t>(30, durTicks / 2);
                            vel = 84;
                            //闷音把midi时值砍半、力度调轻一点
                        } else if (n.articulation == Articulation::Slide) {
                            vel = 106;
                        }
                        events.push_back({startTick, 2, {static_cast<uint8_t>(0x90 | ch), pitch, vel}});
                        events.push_back({startTick + durTicks, 0, {static_cast<uint8_t>(0x80 | ch), pitch, 0}});
                    }
                }
            }
        }

        std::stable_sort(events.begin(), events.end(), [](const MidiEvent& a, const MidiEvent& b) {
            if (a.tick != b.tick) return a.tick < b.tick;
            return a.order < b.order;
        });

        uint32_t prevTick = 0;
        for (const auto& ev : events) {
            const uint32_t delta = (ev.tick >= prevTick) ? (ev.tick - prevTick) : 0;
            appendVlq(trackData, delta);
            trackData.insert(trackData.end(), ev.bytes.begin(), ev.bytes.end());
            prevTick = ev.tick;
            //排序完把绝对tick转成相邻事件的相对时间差写进轨道
        }

        trackData.insert(trackData.end(), {0x00, 0xFF, 0x2F, 0x00});
        writeTrackChunk(out, trackData);
    }

    if (!out.good()) {
        return {false, "写入 MIDI 数据时发生磁盘错误：" + utf8Path};
    }
    return {true, ""};
}

}
