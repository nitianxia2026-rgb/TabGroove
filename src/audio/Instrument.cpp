#include "audio/Instrument.h"
#include "audio/WavReader.h"

#include <algorithm>
#include <cmath>

namespace tabgroove {

namespace {

constexpr float kPi = 3.14159265358979323846f;

double midiToHz(int midiNote) {
    return 440.0 * std::pow(2.0, (static_cast<double>(midiNote) - 69.0) / 12.0);
    //按十二平均律把midi编号转成频率，69对应A4的440Hz
}

float velocityGain(VelocityLevel vel) {
    switch (vel) {
        case VelocityLevel::Ghost:  return 0.36f;
        case VelocityLevel::Normal: return 0.78f;
        case VelocityLevel::Accent: return 1.08f;
    }
    return 0.78f;
    //把鼓的轻音、正常、重音三档映射成不同音量倍数
}

}

////////////弦乐物理建模实现

KarplusStrongInstrument::KarplusStrongInstrument(uint32_t sampleRate, StringToneProfile profile)
    : sampleRate_(std::max<uint32_t>(8000, sampleRate)), profile_(profile) {}

float KarplusStrongInstrument::nextNoise() {
    rngState_ ^= rngState_ << 13;
    rngState_ ^= rngState_ >> 17;
    rngState_ ^= rngState_ << 5;
    return (static_cast<float>(rngState_ & 0xFFFFu) / 32767.5f) - 1.0f;
    //手写一个很轻量的伪随机数，不用系统rand()怕有全局锁拖慢音频线程
}

void KarplusStrongInstrument::triggerStringNote(int midiNote, int durationSamples,
                                                Articulation tech, int stringIdx) {
    const int clampedMidi = std::clamp(midiNote, 24, 96);
    const double targetFreqHz = midiToHz(clampedMidi);
    const double targetDelay = std::clamp(
        static_cast<double>(sampleRate_) / targetFreqHz,
        16.0, static_cast<double>(kMaxDelayLine - 4));
    //采样率除以频率就是这根弦振一圈要经过多少个采样点
    const int slideDuration = std::max(1, static_cast<int>(sampleRate_ * 0.085));
    //手指滑品的时间大概按85ms来算

    if (tech == Articulation::Slide && stringIdx >= 0) {
        for (auto& v : voices_) {
            if (v.active && v.stringIdx == stringIdx && !v.releasing &&
                v.samplesRendered >= static_cast<size_t>(std::ceil(targetDelay)) + 2) {
                v.targetDelay = targetDelay;
                v.slideSamplesLeft = slideDuration;
                v.slideDelayStep = (v.targetDelay - v.currentDelay) / static_cast<double>(slideDuration);
                v.remainingSamples = std::max(static_cast<int>(sampleRate_ * 0.08), durationSamples);
                v.decay = profile_.baseDecay;
                v.alpha = profile_.loopAlpha;
                return;
                //同一根弦上如果已经有音在响而且新音是滑音，就不重新拨弦，直接改延迟长度滑过去
            }
        }
    }

    const int quickFade = std::max(1, static_cast<int>(sampleRate_ * 0.003));
    if (stringIdx >= 0) {
        for (auto& v : voices_) {
            if (v.active && v.stringIdx == stringIdx && !v.releasing) {
                v.releasing = true;
                v.totalReleaseSamples = quickFade;
                v.releaseSamples = quickFade;
                //同一根弦不能同时响两个音，让旧音在3ms里淡出，直接截零会有咔哒爆音
            }
        }
    }

    Voice* chosen = nullptr;
    for (auto& v : voices_) {
        if (!v.active) {
            chosen = &v;
            break;
        }
    }
    if (!chosen) {
        chosen = &voices_[0];
        for (auto& v : voices_) {
            if (v.releasing && !chosen->releasing) {
                chosen = &v;
            } else if (v.remainingSamples < chosen->remainingSamples) {
                chosen = &v;
            }
        }
        //8个复音全占满的话，挑一个快结束或者已经在淡出的槽位抢占过来
    }

    double startDelay = targetDelay;
    if (tech == Articulation::Slide) {
        const int startMidi = std::max(24, clampedMidi - 2);
        startDelay = std::clamp(
            static_cast<double>(sampleRate_) / midiToHz(startMidi),
            16.0, static_cast<double>(kMaxDelayLine - 4));
        //独立滑入音符默认从低两品起音，再滑到目标品位
    }

    const size_t initLen = std::clamp<size_t>(
        static_cast<size_t>(std::ceil(startDelay)) + 2, 16, kMaxDelayLine - 1);

    Voice& v = *chosen;
    v.active = true;
    v.stringIdx = stringIdx;
    v.line.fill(0.0f);
    v.writePos = initLen % kMaxDelayLine;
    //写指针摆在初始激发波形的后面，之后每次固定往后走一格
    v.samplesRendered = 0;
    v.currentDelay = startDelay;
    v.targetDelay = targetDelay;
    v.slideSamplesLeft = (tech == Articulation::Slide) ? slideDuration : 0;
    v.slideDelayStep = (tech == Articulation::Slide)
                           ? (v.targetDelay - v.currentDelay) / static_cast<double>(slideDuration)
                           : 0.0;
    v.lpState = 0.0f;
    v.bodyLp = 0.0f;
    v.releasing = false;
    v.totalReleaseSamples = std::max(1, static_cast<int>(sampleRate_ * 0.018));
    v.releaseSamples = v.totalReleaseSamples;

    v.decay = profile_.baseDecay;
    v.alpha = profile_.loopAlpha;
    v.gain = profile_.outputGain;
    v.remainingSamples = std::max(static_cast<int>(sampleRate_ * 0.05), durationSamples);

    if (tech == Articulation::PalmMute) {
        v.decay = profile_.palmMuteDecay;
        v.alpha = profile_.palmMuteAlpha;
        v.remainingSamples = std::min(v.remainingSamples, static_cast<int>(sampleRate_ * 0.14));
        v.gain = profile_.outputGain * 1.15f;
        //闷音把高频和延音压短，音量稍微抬一点突出拨片颗粒感
    } else if (tech == Articulation::LetRing) {
        v.decay = profile_.letRingDecay;
        v.remainingSamples = std::max(v.remainingSamples, static_cast<int>(sampleRate_ * 1.8));
        //延音把衰减放慢、时值拉长，适合分解和弦
    }

    const size_t pickOffset = std::max<size_t>(1, initLen / 5);
    float smooth = 0.0f;
    const float exciteAlpha = (tech == Articulation::PalmMute) ? 0.35f : 0.72f;
    for (size_t i = 0; i < initLen; ++i) {
        const float raw = nextNoise();
        smooth += exciteAlpha * (raw - smooth);
        v.line[i] = smooth;
        //先填一段平滑过的噪声当作拨弦瞬间的激发信号
    }
    for (size_t i = initLen; i > pickOffset; --i) {
        v.line[i - 1] -= 0.55f * v.line[i - 1 - pickOffset];
        //减掉1/5处的延迟副本，模拟拨片在离琴桥1/5位置拨弦的听感
    }
    float mean = 0.0f;
    for (size_t i = 0; i < initLen; ++i) mean += v.line[i];
    mean /= static_cast<float>(initLen);
    for (size_t i = 0; i < initLen; ++i) v.line[i] -= mean;
    //把平均值减掉去掉直流偏置，免得后面进失真效果器偏心爆音
}

float KarplusStrongInstrument::renderSample() {
    float mix = 0.0f;
    for (auto& v : voices_) {
        if (!v.active) continue;

        if (v.slideSamplesLeft > 0) {
            v.currentDelay += v.slideDelayStep;
            --v.slideSamplesLeft;
            if (v.slideSamplesLeft == 0) {
                v.currentDelay = v.targetDelay;
            }
            //滑音期间每算一个点就微调一点当前延迟长度
        }

        double readPos = static_cast<double>(v.writePos) - v.currentDelay;
        while (readPos < 0.0) {
            readPos += static_cast<double>(kMaxDelayLine);
        }
        const size_t idx0 = static_cast<size_t>(readPos) % kMaxDelayLine;
        const size_t idx1 = (idx0 + 1) % kMaxDelayLine;
        const float frac = static_cast<float>(readPos - std::floor(readPos));
        const float current = v.line[idx0] * (1.0f - frac) + v.line[idx1] * frac;
        //写指针老老实实逐格走，读指针按小数偏移线性插值，高把位音准准得多而且滑音没杂音

        v.lpState = v.alpha * current + (1.0f - v.alpha) * v.lpState;
        const float nextVal = v.lpState * v.decay;
        v.line[v.writePos] = nextVal;
        v.writePos = (v.writePos + 1) % kMaxDelayLine;
        ++v.samplesRendered;
        //过一遍低通再乘衰减系数写回延迟线，高频越振越暗就像真弦一样

        v.bodyLp += 0.06f * (current - v.bodyLp);
        float out = (current + profile_.bodyWarmth * v.bodyLp) * v.gain;
        //掺一点低通分量补琴体共鸣

        if (!v.releasing) {
            if (--v.remainingSamples <= 0) {
                v.releasing = true;
            }
        } else {
            const float env = static_cast<float>(v.releaseSamples) /
                              static_cast<float>(std::max(1, v.totalReleaseSamples));
            out *= std::clamp(env, 0.0f, 1.0f);
            if (--v.releaseSamples <= 0) {
                v.active = false;
            }
            //音符结束阶段线性淡出，归零后回收复音
        }

        mix += out;
    }
    return mix;
}

void KarplusStrongInstrument::reset() {
    for (auto& v : voices_) {
        v.active = false;
    }
}

/////////////木吉他、电吉他、贝斯参数配置

AcousticGuitarInstrument::AcousticGuitarInstrument(uint32_t sampleRate)
    : KarplusStrongInstrument(sampleRate, StringToneProfile{
          0.9965f,
          0.56f,
          0.925f,
          0.22f,
          0.9986f,
          0.22f,
          0.72f
      }) {}

ElectricGuitarInstrument::ElectricGuitarInstrument(uint32_t sampleRate)
    : KarplusStrongInstrument(sampleRate, StringToneProfile{
          0.9972f,
          0.64f,
          0.915f,
          0.18f,
          0.9988f,
          0.08f,
          0.78f
      }) {}

ElectricBassInstrument::ElectricBassInstrument(uint32_t sampleRate)
    : KarplusStrongInstrument(sampleRate, StringToneProfile{
          0.9970f,
          0.34f,
          0.930f,
          0.14f,
          0.9985f,
          0.30f,
          0.58f
      }) {}
      //贝斯低频厚，音量压到0.58稳住下盘不盖过吉他

////////////////真鼓采样器

DrumKitInstrument::DrumKitInstrument(uint32_t sampleRate)
    : sampleRate_(std::max<uint32_t>(8000, sampleRate)) {
    struct PieceFile {
        DrumPiece piece;
        const char* relPath;
    };
    const PieceFile table[kNumPieces] = {
        {DrumPiece::Crash,       "assets/samples/drums/crash.wav"},
        {DrumPiece::ClosedHiHat, "assets/samples/drums/hh_closed.wav"},
        {DrumPiece::OpenHiHat,   "assets/samples/drums/hh_open.wav"},
        {DrumPiece::Ride,        "assets/samples/drums/ride.wav"},
        {DrumPiece::HighTom,     "assets/samples/drums/tom_hi.wav"},
        {DrumPiece::Snare,       "assets/samples/drums/snare.wav"},
        {DrumPiece::FloorTom,    "assets/samples/drums/tom_fl.wav"},
        {DrumPiece::Kick,        "assets/samples/drums/kick.wav"},
    };

    for (const auto& item : table) {
        auto& buf = samples_[pieceIndex(item.piece)];
        const auto resolved = resolveAssetPath(item.relPath);
        if (!loadWavMonoFloat(resolved, buf, sampleRate_) || buf.empty()) {
            generateFallbackSample(item.piece, buf);
            //万一真鼓wav文件丢了或者路径没找到，就用简易合成音兜底，不至于没声
        }
    }
}

size_t DrumKitInstrument::pieceIndex(DrumPiece piece) {
    switch (piece) {
        case DrumPiece::Crash:       return 0;
        case DrumPiece::ClosedHiHat: return 1;
        case DrumPiece::OpenHiHat:   return 2;
        case DrumPiece::Ride:        return 3;
        case DrumPiece::HighTom:     return 4;
        case DrumPiece::Snare:       return 5;
        case DrumPiece::FloorTom:    return 6;
        case DrumPiece::Kick:        return 7;
    }
    return 7;
}

void DrumKitInstrument::generateFallbackSample(DrumPiece piece, std::vector<float>& out) {
    const size_t len = static_cast<size_t>(sampleRate_ * 0.18f);
    out.resize(len);
    const float baseFreq = (piece == DrumPiece::Kick) ? 65.0f
                         : (piece == DrumPiece::Snare) ? 190.0f
                         : 420.0f;
    for (size_t i = 0; i < len; ++i) {
        const float t = static_cast<float>(i) / static_cast<float>(sampleRate_);
        const float env = std::exp(-t * 24.0f);
        out[i] = std::sin(2.0f * kPi * baseFreq * t) * env * 0.7f;
    }
}

void DrumKitInstrument::triggerDrumHit(DrumPiece piece, VelocityLevel vel) {
    if (piece == DrumPiece::ClosedHiHat) {
        const int chokeLen = std::max(1, static_cast<int>(sampleRate_ * 0.010));
        for (auto& v : voices_) {
            if (v.active && v.piece == DrumPiece::OpenHiHat && !v.choking) {
                v.choking = true;
                v.totalChokeSamples = chokeLen;
                v.chokeSamplesLeft = chokeLen;
                //踩下闭镲的时候，让正在响的开镲在10ms内刹停，模拟真实踩镲闭合
            }
        }
    }

    DrumVoice* chosen = nullptr;
    for (auto& v : voices_) {
        if (!v.active) {
            chosen = &v;
            break;
        }
    }
    if (!chosen) {
        chosen = &voices_[0];
        for (auto& v : voices_) {
            if (v.cursor > chosen->cursor) {
                chosen = &v;
            }
        }
        //16个鼓复音全满就抢占播得最久快播完的那个
    }

    chosen->active = true;
    chosen->piece = piece;
    chosen->cursor = 0;
    chosen->gain = velocityGain(vel);
    chosen->choking = false;
    chosen->chokeSamplesLeft = 0;
    chosen->totalChokeSamples = 1;
}

float DrumKitInstrument::renderSample() {
    float mix = 0.0f;
    for (auto& v : voices_) {
        if (!v.active) continue;
        const auto& buf = samples_[pieceIndex(v.piece)];
        if (v.cursor >= buf.size()) {
            v.active = false;
            continue;
        }

        float s = buf[v.cursor++] * v.gain;
        if (v.choking) {
            const float env = static_cast<float>(v.chokeSamplesLeft) /
                              static_cast<float>(std::max(1, v.totalChokeSamples));
            s *= std::clamp(env, 0.0f, 1.0f);
            if (--v.chokeSamplesLeft <= 0) {
                v.active = false;
            }
            //正在被闭镲截断的开镲在这里线性衰减到0
        }
        mix += s;
    }
    return mix;
}

void DrumKitInstrument::reset() {
    for (auto& v : voices_) {
        v.active = false;
    }
}

//////////乐器工厂

std::unique_ptr<Instrument> createInstrument(InstrumentKind kind, uint32_t sampleRate) {
    switch (kind) {
        case InstrumentKind::AcousticGuitar:
            return std::make_unique<AcousticGuitarInstrument>(sampleRate);
        case InstrumentKind::ElectricGuitar:
            return std::make_unique<ElectricGuitarInstrument>(sampleRate);
        case InstrumentKind::ElectricBass:
            return std::make_unique<ElectricBassInstrument>(sampleRate);
        case InstrumentKind::DrumKit:
            return std::make_unique<DrumKitInstrument>(sampleRate);
    }
    return std::make_unique<ElectricGuitarInstrument>(sampleRate);
}

}
