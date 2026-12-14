#pragma once

#include "DataTypes.h"

#include <array>
#include <cstdint>
#include <memory>
#include <vector>

namespace tabgroove {

// 乐器发声抽象基类：所有合成器与采样器统一通过此多态接口接入离线渲染和实时引擎
class Instrument {
public:
    virtual ~Instrument() = default;

    virtual InstrumentKind kind() const = 0;

    // 触发弦乐音符（默认空实现，由弦乐子类覆写）
    virtual void triggerStringNote(int midiNote, int durationSamples,
                                   Articulation tech, int stringIdx) {
        (void)midiNote;
        (void)durationSamples;
        (void)tech;
        (void)stringIdx;
    }

    // 触发鼓件打击（默认空实现，由鼓组子类覆写）
    virtual void triggerDrumHit(DrumPiece piece, VelocityLevel vel) {
        (void)piece;
        (void)vel;
    }

    // 音频回调热路径：逐采样点输出 [-1, 1] 附近浮点信号，严格禁止堆内存分配
    virtual float renderSample() = 0;
    virtual void reset() = 0;
};

// 弦乐音色参数配置（供木吉他 / 电吉他 / 电贝斯三子类差异化建模）
struct StringToneProfile {
    float baseDecay = 0.996f;       // 正常拨弦衰减系数
    float loopAlpha = 0.50f;        // Karplus-Strong 环路低通系数（越小越暗越闷）
    float palmMuteDecay = 0.925f;   // 闷音衰减系数
    float palmMuteAlpha = 0.18f;    // 闷音高频强阻尼
    float letRingDecay = 0.9985f;   // 延音衰减系数
    float bodyWarmth = 0.12f;       // 琴体共鸣低频补偿
    float outputGain = 0.65f;       // 乐器级混音平衡增益
};

// Karplus-Strong 拨弦物理建模基类（固定 8 复音池，零堆分配）
class KarplusStrongInstrument : public Instrument {
public:
    KarplusStrongInstrument(uint32_t sampleRate, StringToneProfile profile);

    void triggerStringNote(int midiNote, int durationSamples,
                           Articulation tech, int stringIdx) override;
    float renderSample() override;
    void reset() override;

protected:
    static constexpr size_t kMaxVoices = 8;
    static constexpr size_t kMaxDelayLine = 2048; // 足以覆盖 44.1kHz 下 E1(41.2Hz) 贝斯最低音

    struct Voice {
        bool active = false;
        int stringIdx = -1;
        int remainingSamples = 0;
        int releaseSamples = 0;
        int totalReleaseSamples = 1;
        bool releasing = false;

        std::array<float, kMaxDelayLine> line{};
        size_t writePos = 0;
        size_t samplesRendered = 0;
        double currentDelay = 100.0;
        double targetDelay = 100.0;
        double slideDelayStep = 0.0;
        int slideSamplesLeft = 0;

        float lpState = 0.0f;
        float decay = 0.995f;
        float alpha = 0.5f;
        float gain = 0.7f;
        float bodyLp = 0.0f;
    };

    uint32_t sampleRate_ = 44100;
    StringToneProfile profile_;
    std::array<Voice, kMaxVoices> voices_{};
    uint32_t rngState_ = 0x12345678u;

    float nextNoise();
};

class AcousticGuitarInstrument final : public KarplusStrongInstrument {
public:
    explicit AcousticGuitarInstrument(uint32_t sampleRate = 44100);
    InstrumentKind kind() const override { return InstrumentKind::AcousticGuitar; }
};

class ElectricGuitarInstrument final : public KarplusStrongInstrument {
public:
    explicit ElectricGuitarInstrument(uint32_t sampleRate = 44100);
    InstrumentKind kind() const override { return InstrumentKind::ElectricGuitar; }
};

class ElectricBassInstrument final : public KarplusStrongInstrument {
public:
    explicit ElectricBassInstrument(uint32_t sampleRate = 44100);
    InstrumentKind kind() const override { return InstrumentKind::ElectricBass; }
};

// 真鼓 WAV 采样器（固定 16 复音池，零堆分配，支持闭镲 Choke 截断开镲）
class DrumKitInstrument final : public Instrument {
public:
    explicit DrumKitInstrument(uint32_t sampleRate = 44100);

    InstrumentKind kind() const override { return InstrumentKind::DrumKit; }
    void triggerDrumHit(DrumPiece piece, VelocityLevel vel) override;
    float renderSample() override;
    void reset() override;

private:
    static constexpr size_t kNumPieces = 8;
    static constexpr size_t kMaxVoices = 16;

    struct DrumVoice {
        bool active = false;
        DrumPiece piece = DrumPiece::Kick;
        size_t cursor = 0;
        float gain = 1.0f;
        bool choking = false;
        int chokeSamplesLeft = 0;
        int totalChokeSamples = 1;
    };

    uint32_t sampleRate_ = 44100;
    std::array<std::vector<float>, kNumPieces> samples_{};
    std::array<DrumVoice, kMaxVoices> voices_{};

    static size_t pieceIndex(DrumPiece piece);
    void generateFallbackSample(DrumPiece piece, std::vector<float>& out);
};

// 简单工厂：按乐器枚举创建对应发声体
std::unique_ptr<Instrument> createInstrument(InstrumentKind kind, uint32_t sampleRate = 44100);

} // namespace tabgroove
