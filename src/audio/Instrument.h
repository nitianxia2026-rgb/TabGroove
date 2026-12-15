#pragma once

#include "DataTypes.h"

#include <array>
#include <cstdint>
#include <memory>
#include <vector>

namespace tabgroove {

class Instrument {
//所有发声乐器的基类，离线导出和实时播音都靠这个统一接口取声音
public:
    virtual ~Instrument() = default;

    virtual InstrumentKind kind() const = 0;

    virtual void triggerStringNote(int midiNote, int durationSamples,
                                   Articulation tech, int stringIdx) {
        (void)midiNote;
        (void)durationSamples;
        (void)tech;
        (void)stringIdx;
        //默认空实现，弦乐子类自己去重写
    }

    virtual void triggerDrumHit(DrumPiece piece, VelocityLevel vel) {
        (void)piece;
        (void)vel;
        //默认空实现，鼓组子类自己去重写
    }

    virtual float renderSample() = 0;
    //每调一次吐出1个采样点，范围大概在-1到1之间，里面不能分配堆内存
    virtual void reset() = 0;
};

struct StringToneProfile {
//不同弦乐器的音色参数包，靠它把木吉他、电吉他、贝斯区分开
    float baseDecay = 0.996f;
    float loopAlpha = 0.50f;
    //延迟环路里的低通系数，越小声音越暗越闷
    float palmMuteDecay = 0.925f;
    float palmMuteAlpha = 0.18f;
    float letRingDecay = 0.9985f;
    float bodyWarmth = 0.12f;
    //琴体低频共鸣补偿
    float outputGain = 0.65f;
};

////////////拨弦物理建模基类

class KarplusStrongInstrument : public Instrument {
public:
    KarplusStrongInstrument(uint32_t sampleRate, StringToneProfile profile);

    void triggerStringNote(int midiNote, int durationSamples,
                           Articulation tech, int stringIdx) override;
    float renderSample() override;
    void reset() override;

protected:
    static constexpr size_t kMaxVoices = 8;
    static constexpr size_t kMaxDelayLine = 2048;
    //定长数组，2048够44.1kHz下贝斯最低音E1(41.2Hz)用了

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

///////////////真鼓wav采样器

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
    //构造的时候就把8个真鼓wav读进内存，播音时直接读数组
    std::array<DrumVoice, kMaxVoices> voices_{};

    static size_t pieceIndex(DrumPiece piece);
    void generateFallbackSample(DrumPiece piece, std::vector<float>& out);
};

std::unique_ptr<Instrument> createInstrument(InstrumentKind kind, uint32_t sampleRate = 44100);
//按乐器枚举创建对应发声对象的工厂函数

}
