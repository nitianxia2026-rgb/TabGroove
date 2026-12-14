#include "audio/AudioEffect.h"

#include <algorithm>
#include <cmath>

namespace tabgroove {

namespace {
constexpr float kPi = 3.14159265358979323846f;

float onePoleAlpha(float cutoffHz, uint32_t sampleRate) {
    const float sr = static_cast<float>(std::max<uint32_t>(8000, sampleRate));
    const float rc = 1.0f / (2.0f * kPi * std::max(20.0f, cutoffHz));
    const float dt = 1.0f / sr;
    return dt / (rc + dt);
}
} // namespace

// ============================================================================
// OverdriveEffect
// ============================================================================

OverdriveEffect::OverdriveEffect(uint32_t sampleRate)
    : cabLpAlpha_(onePoleAlpha(4200.0f, sampleRate)) {}

float OverdriveEffect::processSample(float input) {
    if (!isEnabled()) return input;

    // 1. 前置高通（~120Hz）收紧低频，避免强力和弦闷音发糊
    const float hp = 0.982f * (hpPrevOut_ + input - hpPrevIn_);
    hpPrevIn_ = input;
    hpPrevOut_ = hp;

    // 2. 非对称软削波产生偶次谐波（温暖摇滚过载感）
    const float driven = hp * 5.2f + 0.08f;
    const float clipped = std::tanh(driven) - std::tanh(0.08f);

    // 3. 模拟 4x12 吉他箱体高频滚降，消除刺耳数码毛刺
    cabLpState_ += cabLpAlpha_ * (clipped - cabLpState_);
    return cabLpState_ * 0.72f;
}

void OverdriveEffect::reset() {
    hpPrevIn_ = 0.0f;
    hpPrevOut_ = 0.0f;
    cabLpState_ = 0.0f;
}

// ============================================================================
// DelayEffect
// ============================================================================

DelayEffect::DelayEffect(uint32_t sampleRate, float delayMs, float feedback, float wetMix)
    : feedback_(std::clamp(feedback, 0.0f, 0.85f)),
      wetMix_(std::clamp(wetMix, 0.0f, 0.85f)) {
    const size_t delaySamples = std::max<size_t>(
        1, static_cast<size_t>(static_cast<float>(sampleRate) * delayMs / 1000.0f));
    buffer_.assign(delaySamples, 0.0f);
}

float DelayEffect::processSample(float input) {
    if (!isEnabled() || buffer_.empty()) return input;

    const float delayed = buffer_[writeIndex_];
    buffer_[writeIndex_] = std::clamp(input + delayed * feedback_, -2.0f, 2.0f);
    writeIndex_ = (writeIndex_ + 1) % buffer_.size();
    return input + delayed * wetMix_;
}

void DelayEffect::reset() {
    std::fill(buffer_.begin(), buffer_.end(), 0.0f);
    writeIndex_ = 0;
}

// ============================================================================
// LowPassEffect
// ============================================================================

LowPassEffect::LowPassEffect(uint32_t sampleRate, float cutoffHz)
    : alpha_(onePoleAlpha(cutoffHz, sampleRate)) {}

float LowPassEffect::processSample(float input) {
    if (!isEnabled()) return input;
    state_ += alpha_ * (input - state_);
    return state_;
}

void LowPassEffect::reset() {
    state_ = 0.0f;
}

// ============================================================================
// Factory
// ============================================================================

std::vector<std::unique_ptr<AudioEffect>> createDefaultEffectChain(uint32_t sampleRate) {
    std::vector<std::unique_ptr<AudioEffect>> chain;
    chain.reserve(3);
    chain.push_back(std::make_unique<OverdriveEffect>(sampleRate));
    chain.push_back(std::make_unique<DelayEffect>(sampleRate));
    chain.push_back(std::make_unique<LowPassEffect>(sampleRate));
    return chain;
}

} // namespace tabgroove
