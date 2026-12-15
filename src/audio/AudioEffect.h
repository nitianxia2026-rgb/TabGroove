#pragma once

#include "DataTypes.h"

#include <cstdint>
#include <memory>
#include <vector>

namespace tabgroove {

class AudioEffect {
//效果器基类，所有效果器都走processSample处理单个采样点
public:
    virtual ~AudioEffect() = default;

    bool isEnabled() const { return enabled_; }
    void setEnabled(bool enabled) { enabled_ = enabled; }

    virtual EffectKind kind() const = 0;
    virtual float processSample(float input) = 0;
    //在音频回调里跑的，不能在这里面分配堆内存
    virtual void reset() = 0;

private:
    bool enabled_ = false;
};

/////////过载失真

class OverdriveEffect final : public AudioEffect {
public:
    explicit OverdriveEffect(uint32_t sampleRate = 44100);
    EffectKind kind() const override { return EffectKind::Overdrive; }
    float processSample(float input) override;
    void reset() override;

private:
    float hpPrevIn_ = 0.0f;
    float hpPrevOut_ = 0.0f;
    float cabLpState_ = 0.0f;
    float cabLpAlpha_ = 0.45f;
};

////////////反馈延迟

class DelayEffect final : public AudioEffect {
public:
    explicit DelayEffect(uint32_t sampleRate = 44100, float delayMs = 250.0f,
                         float feedback = 0.32f, float wetMix = 0.28f);
    EffectKind kind() const override { return EffectKind::Delay; }
    float processSample(float input) override;
    void reset() override;

private:
    std::vector<float> buffer_;
    //构造的时候就分配好固定大小的环形缓冲
    size_t writeIndex_ = 0;
    float feedback_ = 0.32f;
    float wetMix_ = 0.28f;
};

////////低通滤波

class LowPassEffect final : public AudioEffect {
public:
    explicit LowPassEffect(uint32_t sampleRate = 44100, float cutoffHz = 1800.0f);
    EffectKind kind() const override { return EffectKind::LowPass; }
    float processSample(float input) override;
    void reset() override;

private:
    float alpha_ = 0.2f;
    float state_ = 0.0f;
};

std::vector<std::unique_ptr<AudioEffect>> createDefaultEffectChain(uint32_t sampleRate = 44100);
//按过载、延迟、低通的顺序给单条音轨配好效果链

}
