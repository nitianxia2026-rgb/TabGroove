#pragma once

#include "DataTypes.h"

#include <cstdint>
#include <memory>
#include <vector>

namespace tabgroove {

// 效果器抽象基类：所有数字音频效果器统一通过 processSample() 接入音轨效果链
class AudioEffect {
public:
    virtual ~AudioEffect() = default;

    bool isEnabled() const { return enabled_; }
    void setEnabled(bool enabled) { enabled_ = enabled; }

    virtual EffectKind kind() const = 0;
    // 音频回调热路径：严格禁止堆内存分配
    virtual float processSample(float input) = 0;
    virtual void reset() = 0;

private:
    bool enabled_ = false;
};

// 1. 过载失真效果器（非对称电子管软削波 + 4x12 吉他箱体高频滚降）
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

// 2. 反馈延迟效果器（250ms 固定环状缓冲区，运行期零堆分配）
class DelayEffect final : public AudioEffect {
public:
    explicit DelayEffect(uint32_t sampleRate = 44100, float delayMs = 250.0f,
                         float feedback = 0.32f, float wetMix = 0.28f);
    EffectKind kind() const override { return EffectKind::Delay; }
    float processSample(float input) override;
    void reset() override;

private:
    std::vector<float> buffer_;
    size_t writeIndex_ = 0;
    float feedback_ = 0.32f;
    float wetMix_ = 0.28f;
};

// 3. 一阶低通温暖滤波器（约 1800Hz 截止）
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

// 为单条音轨创建标准 3 级效果链（Overdrive -> Delay -> LowPass）
std::vector<std::unique_ptr<AudioEffect>> createDefaultEffectChain(uint32_t sampleRate = 44100);

} // namespace tabgroove
