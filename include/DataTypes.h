#pragma once
#include <string>
#include <vector>

namespace tabgroove {

enum class InstrumentKind { AcousticGuitar, ElectricGuitar, ElectricBass, DrumKit };
enum class Articulation   { Normal, PalmMute, LetRing, Slide };
enum class DrumPiece      { Crash, ClosedHiHat, OpenHiHat, Ride, HighTom, Snare, FloorTom, Kick };
enum class VelocityLevel  { Ghost, Normal, Accent };
enum class EffectKind     { Overdrive, Delay, LowPass };

struct Result {
    bool ok = true;
    std::string message; // ok==false 时存放可直接弹窗展示的 UTF-8 中文错误说明
};

struct StringNoteData {//品位+时值+演奏技巧->弦演奏单位
    int fret = -1;               // -1 表示该槽无音符；有效品位 0..24
    int durationSteps = 4;       // 持续槽数：1(十六分), 2(八分), 4(四分), 8(二分), 16(全)
    Articulation articulation = Articulation::Normal;
};

struct DrumHitData {//器件+力度->鼓演奏单位
    DrumPiece piece = DrumPiece::Kick;
    VelocityLevel velocity = VelocityLevel::Normal;
};

struct StringMeasureData {//某小节的刻画->6弦*16位置定大小二维数组
    // 维度固定为 notes[stringIdx][slotIdx]
    // stringIdx: 0 为最顶上第 1 弦(最高音), stringCount（总弦数）-1=5 为最底下最低音弦
    // slotIdx:   0 .. slotsPerBar（总格数）-1 (4/4拍为16, 3/4拍为12)
    std::vector<std::vector<StringNoteData>> notes;
};

struct DrumMeasureData {//某小节的刻画->16位置*变长口袋的变长数组（按位置展开的锯齿形）
    // 维度固定为 slotHits[slotIdx]，存放该槽同时敲击的所有鼓件（同槽闭镲与开镲自动互斥）
    std::vector<std::vector<DrumHitData>> slotHits;
};

struct TrackSnapshot {
    std::string name;//音轨名称
    InstrumentKind kind = InstrumentKind::ElectricGuitar;//乐器类型
    int stringCount = 6;                 // 吉他=6, 贝斯=4, 爵士鼓=0
    std::vector<int> tuningMidi;         // 存放每根弦空弦音高。长度=stringCount，从 0(1弦) 到 stringCount-1
    float volume = 0.8f;                 // 0.0f .. 1.0f
    bool muted = false;
    bool soloed = false;
    bool overdriveEnabled = false;
    bool delayEnabled = false;
    bool lowPassEnabled = false;

    std::vector<StringMeasureData> stringMeasures; // 这个轨道的整个谱子快照，由小节构成一维数组。kind != DrumKit 时有效，长度=measureCount
    std::vector<DrumMeasureData>   drumMeasures;   // kind == DrumKit 时有效，长度=measureCount
};

struct SongSnapshot {
    std::string title = "Untitled";
    int bpm = 120;                       // 40 .. 240
    int beatsPerBar = 4;                 // 4 或 3
    int slotsPerBar = 16;                // 固定 = beatsPerBar * 4
    int measureCount = 4;                // >= 1
    bool metronomeEnabled = false;
    std::vector<TrackSnapshot> tracks;   // >= 1
};

struct PlayheadState {
    bool isPlaying = false;
    int currentMeasure = 0;
    int currentSlot = 0;
    float slotProgress = 0.0f;           // 0.0f .. 1.0f，当前槽内部进度
};

// 鼓五线谱半线距纵坐标工具函数（五线谱5条黑线固定画在 step = 2, 4, 6, 8, 10）
inline int drumPieceStaffStep(DrumPiece p) {
    switch (p) {
        case DrumPiece::Crash:       return 0; // 上加一线
        case DrumPiece::ClosedHiHat: return 1; // 第5线上方
        case DrumPiece::OpenHiHat:   return 1; // 第5线上方(画带圈叉)
        case DrumPiece::Ride:        return 2; // 第5线
        case DrumPiece::HighTom:     return 3; // 第4间
        case DrumPiece::Snare:       return 5; // 第3间
        case DrumPiece::FloorTom:    return 7; // 第2间
        case DrumPiece::Kick:        return 9; // 第1间
    }
    return 9;
}

} // namespace tabgroove
