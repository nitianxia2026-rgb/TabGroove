#include "io/ProjectSerializer.h"
#include "audio/WavReader.h"
#include "json.hpp"

#include <algorithm>
#include <exception>
#include <fstream>
#include <memory>

namespace tabgroove {

namespace {

using json = nlohmann::json;

//////////枚举和字符串互转，方便存成一眼能看懂的json

std::string kindToString(InstrumentKind kind) {
    switch (kind) {
        case InstrumentKind::AcousticGuitar: return "AcousticGuitar";
        case InstrumentKind::ElectricGuitar: return "ElectricGuitar";
        case InstrumentKind::ElectricBass:   return "ElectricBass";
        case InstrumentKind::DrumKit:        return "DrumKit";
    }
    return "ElectricGuitar";
}

InstrumentKind stringToKind(const std::string& s) {
    if (s == "AcousticGuitar") return InstrumentKind::AcousticGuitar;
    if (s == "ElectricGuitar") return InstrumentKind::ElectricGuitar;
    if (s == "ElectricBass")   return InstrumentKind::ElectricBass;
    if (s == "DrumKit")        return InstrumentKind::DrumKit;
    return InstrumentKind::ElectricGuitar;
}

std::string articulationToString(Articulation tech) {
    switch (tech) {
        case Articulation::Normal:   return "Normal";
        case Articulation::PalmMute: return "PalmMute";
        case Articulation::LetRing:  return "LetRing";
        case Articulation::Slide:    return "Slide";
    }
    return "Normal";
}

Articulation stringToArticulation(const std::string& s) {
    if (s == "PalmMute") return Articulation::PalmMute;
    if (s == "LetRing")  return Articulation::LetRing;
    if (s == "Slide")    return Articulation::Slide;
    return Articulation::Normal;
}

std::string drumPieceToString(DrumPiece piece) {
    switch (piece) {
        case DrumPiece::Crash:       return "Crash";
        case DrumPiece::ClosedHiHat: return "ClosedHiHat";
        case DrumPiece::OpenHiHat:   return "OpenHiHat";
        case DrumPiece::Ride:        return "Ride";
        case DrumPiece::HighTom:     return "HighTom";
        case DrumPiece::Snare:       return "Snare";
        case DrumPiece::FloorTom:    return "FloorTom";
        case DrumPiece::Kick:        return "Kick";
    }
    return "Kick";
}

bool stringToDrumPiece(const std::string& s, DrumPiece& out) {
    if (s == "Crash")       { out = DrumPiece::Crash; return true; }
    if (s == "ClosedHiHat") { out = DrumPiece::ClosedHiHat; return true; }
    if (s == "OpenHiHat")   { out = DrumPiece::OpenHiHat; return true; }
    if (s == "Ride")        { out = DrumPiece::Ride; return true; }
    if (s == "HighTom")     { out = DrumPiece::HighTom; return true; }
    if (s == "Snare")       { out = DrumPiece::Snare; return true; }
    if (s == "FloorTom")    { out = DrumPiece::FloorTom; return true; }
    if (s == "Kick")        { out = DrumPiece::Kick; return true; }
    return false;
}

std::string velocityToString(VelocityLevel vel) {
    switch (vel) {
        case VelocityLevel::Ghost:  return "Ghost";
        case VelocityLevel::Normal: return "Normal";
        case VelocityLevel::Accent: return "Accent";
    }
    return "Normal";
}

VelocityLevel stringToVelocity(const std::string& s) {
    if (s == "Ghost")  return VelocityLevel::Ghost;
    if (s == "Accent") return VelocityLevel::Accent;
    return VelocityLevel::Normal;
}

}

////////////保存工程为json

Result saveProjectToJson(const SongSnapshot& song, const std::string& utf8Path) {
    try {
        json root;
        root["version"] = 1;
        root["title"] = song.title;
        root["bpm"] = song.bpm;
        root["beatsPerBar"] = song.beatsPerBar;
        root["measureCount"] = song.measureCount;
        root["metronomeEnabled"] = song.metronomeEnabled;

        json tracksJson = json::array();
        for (const auto& t : song.tracks) {
            json tj;
            tj["name"] = t.name;
            tj["kind"] = kindToString(t.kind);
            tj["volume"] = t.volume;
            tj["muted"] = t.muted;
            tj["soloed"] = t.soloed;
            tj["effects"] = {
                {"overdrive", t.overdriveEnabled},
                {"delay", t.delayEnabled},
                {"lowPass", t.lowPassEnabled}
            };

            if (t.kind == InstrumentKind::DrumKit) {
                json measuresJson = json::array();
                for (const auto& m : t.drumMeasures) {
                    json hitsJson = json::array();
                    for (size_t slot = 0; slot < m.slotHits.size(); ++slot) {
                        for (const auto& h : m.slotHits[slot]) {
                            hitsJson.push_back({
                                {"slot", static_cast<int>(slot)},
                                {"piece", drumPieceToString(h.piece)},
                                {"velocity", velocityToString(h.velocity)}
                            });
                        }
                    }
                    measuresJson.push_back(std::move(hitsJson));
                }
                tj["drumMeasures"] = std::move(measuresJson);
            } else {
                json measuresJson = json::array();
                for (const auto& m : t.stringMeasures) {
                    json notesJson = json::array();
                    for (size_t sIdx = 0; sIdx < m.notes.size(); ++sIdx) {
                        const auto& row = m.notes[sIdx];
                        for (size_t slot = 0; slot < row.size(); ++slot) {
                            const auto& n = row[slot];
                            if (n.fret >= 0) {
                                notesJson.push_back({
                                    {"string", static_cast<int>(sIdx)},
                                    {"slot", static_cast<int>(slot)},
                                    {"fret", n.fret},
                                    {"duration", n.durationSteps},
                                    {"articulation", articulationToString(n.articulation)}
                                });
                                //只存有音符的格子，空格不写进json，文件小很多也干净
                            }
                        }
                    }
                    measuresJson.push_back(std::move(notesJson));
                }
                tj["stringMeasures"] = std::move(measuresJson);
            }
            tracksJson.push_back(std::move(tj));
        }
        root["tracks"] = std::move(tracksJson);

        std::ofstream out(toFsPath(utf8Path), std::ios::binary);
        if (!out.is_open()) {
            return {false, "无法写入工程文件，请检查路径与权限：" + utf8Path};
        }
        out << root.dump(2) << '\n';
        //缩进2格输出，人工打开也方便看
        if (!out.good()) {
            return {false, "写入工程文件时发生磁盘错误：" + utf8Path};
        }
        return {true, ""};
    } catch (const std::exception& e) {
        return {false, std::string("工程序列化失败：") + e.what()};
    }
}

///////////////从json读取工程

Result loadProjectFromJson(const std::string& utf8Path, SongModel& outSong) {
    std::ifstream in(toFsPath(utf8Path), std::ios::binary);
    if (!in.is_open()) {
        return {false, "无法打开工程文件，请检查路径是否存在：" + utf8Path};
    }

    try {
        json root;
        in >> root;
        if (!root.is_object()) {
            return {false, "工程文件格式无效：根节点必须为 JSON 对象"};
        }
        if (!root.contains("tracks") || !root["tracks"].is_array() || root["tracks"].empty()) {
            return {false, "工程文件缺少有效的音轨列表（tracks）"};
        }

        SongModel parsed;
        parsed.title = root.value("title", std::string("Untitled"));
        parsed.bpm = std::clamp(root.value("bpm", 120), 40, 240);
        const int rawBeats = root.value("beatsPerBar", 4);
        parsed.beatsPerBar = (rawBeats == 3) ? 3 : 4;
        parsed.slotsPerBar = parsed.beatsPerBar * 4;
        parsed.measureCount = std::clamp(root.value("measureCount", 4), 1, 256);
        parsed.metronomeEnabled = root.value("metronomeEnabled", false);
        //全部字段都带默认值和范围限制，少字段也不会崩

        for (const auto& tj : root["tracks"]) {
            if (!tj.is_object()) continue;
            const InstrumentKind kind = stringToKind(tj.value("kind", std::string("ElectricGuitar")));
            const std::string name = tj.value("name", std::string("Track"));

            auto track = createTrack(kind, name, parsed.measureCount, parsed.slotsPerBar);
            track->setVolume(tj.value("volume", 0.8f));
            track->setMuted(tj.value("muted", false));
            track->setSoloed(tj.value("soloed", false));

            if (tj.contains("effects") && tj["effects"].is_object()) {
                const auto& fx = tj["effects"];
                track->setEffectEnabled(EffectKind::Overdrive, fx.value("overdrive", false));
                track->setEffectEnabled(EffectKind::Delay, fx.value("delay", false));
                track->setEffectEnabled(EffectKind::LowPass, fx.value("lowPass", false));
            }

            if (kind == InstrumentKind::DrumKit) {
                auto* drumTrack = dynamic_cast<DrumTrack*>(track.get());
                if (drumTrack && tj.contains("drumMeasures") && tj["drumMeasures"].is_array()) {
                    const auto& measuresJson = tj["drumMeasures"];
                    const size_t limit = std::min(measuresJson.size(),
                                                  static_cast<size_t>(parsed.measureCount));
                    for (size_t m = 0; m < limit; ++m) {
                        if (!measuresJson[m].is_array()) continue;
                        for (const auto& hj : measuresJson[m]) {
                            if (!hj.is_object()) continue;
                            DrumPiece piece = DrumPiece::Kick;
                            if (!stringToDrumPiece(hj.value("piece", std::string()), piece)) {
                                continue;
                            }
                            const int slot = hj.value("slot", -1);
                            const VelocityLevel vel = stringToVelocity(hj.value("velocity", std::string("Normal")));
                            drumTrack->setHit(static_cast<int>(m), slot, piece, vel);
                        }
                    }
                }
            } else {
                auto* stringTrack = dynamic_cast<StringTrack*>(track.get());
                if (stringTrack && tj.contains("stringMeasures") && tj["stringMeasures"].is_array()) {
                    const auto& measuresJson = tj["stringMeasures"];
                    const size_t limit = std::min(measuresJson.size(),
                                                  static_cast<size_t>(parsed.measureCount));
                    for (size_t m = 0; m < limit; ++m) {
                        if (!measuresJson[m].is_array()) continue;
                        for (const auto& nj : measuresJson[m]) {
                            if (!nj.is_object()) continue;
                            const int sIdx = nj.value("string", -1);
                            const int slot = nj.value("slot", -1);
                            const int fret = nj.value("fret", -1);
                            const int dur = nj.value("duration", 4);
                            const Articulation tech = stringToArticulation(
                                nj.value("articulation", std::string("Normal")));
                            if (fret >= 0) {
                                stringTrack->setNote(static_cast<int>(m), slot, sIdx, fret, dur, tech);
                            }
                        }
                    }
                }
            }

            parsed.tracks.push_back(std::move(track));
        }

        if (parsed.tracks.empty()) {
            return {false, "工程文件中没有可加载的有效音轨"};
        }

        outSong = std::move(parsed);
        //全部解析成功后再move给外部，中途失败不会破坏当前正在编辑的工程
        return {true, ""};
    } catch (const std::exception& e) {
        return {false, std::string("工程文件 JSON 解析失败：") + e.what()};
    }
}

}
