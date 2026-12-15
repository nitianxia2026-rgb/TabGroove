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
    //算一阶低通滤波系数，截止频率越低声音越闷越暖
}
}

///////////过载失真效果器

OverdriveEffect::OverdriveEffect(uint32_t sampleRate)
    : cabLpAlpha_(onePoleAlpha(4200.0f, sampleRate)) {}
    //4.2kHz大概模拟吉他箱体喇叭自己滚掉高频的感觉

float OverdriveEffect::processSample(float input) {
    if (!isEnabled()) return input;
    //没开开关就直接原样放行

    const float hp = 0.982f * (hpPrevOut_ + input - hpPrevIn_);
    hpPrevIn_ = input;
    hpPrevOut_ = hp;
    //先过一个高通把太浑的低频切掉一点，不然弹强力和弦闷音会发糊

    const float driven = hp * 5.2f + 0.08f;
    const float clipped = std::tanh(driven) - std::tanh(0.08f);
    //放大后用tanh软削波出失真感，加0.08偏置让上下不对称更好听，后面再把直流偏置减回来

    cabLpState_ += cabLpAlpha_ * (clipped - cabLpState_);
    return cabLpState_ * 0.72f;
    //最后过一遍低通把刺耳的数码毛刺压下去，顺便降一点音量平衡
}

void OverdriveEffect::reset() {
    hpPrevIn_ = 0.0f;
    hpPrevOut_ = 0.0f;
    cabLpState_ = 0.0f;
}

///////////////延迟回声效果器

DelayEffect::DelayEffect(uint32_t sampleRate, float delayMs, float feedback, float wetMix)
    : feedback_(std::clamp(feedback, 0.0f, 0.85f)),
      wetMix_(std::clamp(wetMix, 0.0f, 0.85f)) {
      //反馈封顶0.85，免得回声越叠越大最后啸叫
    const size_t delaySamples = std::max<size_t>(
        1, static_cast<size_t>(static_cast<float>(sampleRate) * delayMs / 1000.0f));
    buffer_.assign(delaySamples, 0.0f);
    //提前把环形缓冲开辟好，后面播音的时候不再new
}

float DelayEffect::processSample(float input) {
    if (!isEnabled() || buffer_.empty()) return input;

    const float delayed = buffer_[writeIndex_];
    //拿出前面存好的延迟声音
    buffer_[writeIndex_] = std::clamp(input + delayed * feedback_, -2.0f, 2.0f);
    //把当前声音和衰减后的回声混一起写回去，形成渐渐变小的多次回声
    writeIndex_ = (writeIndex_ + 1) % buffer_.size();
    return input + delayed * wetMix_;
    //干声加上按比例调好的湿声输出
}

void DelayEffect::reset() {
    std::fill(buffer_.begin(), buffer_.end(), 0.0f);
    //停播或者跳转的时候清空残留回声
    writeIndex_ = 0;
}

//////////低通滤波效果器

LowPassEffect::LowPassEffect(uint32_t sampleRate, float cutoffHz)
    : alpha_(onePoleAlpha(cutoffHz, sampleRate)) {}

float LowPassEffect::processSample(float input) {
    if (!isEnabled()) return input;
    state_ += alpha_ * (input - state_);
    //很经典的一阶平滑低通公式
    return state_;
}

void LowPassEffect::reset() {
    state_ = 0.0f;
}

////////////默认效果链工厂

std::vector<std::unique_ptr<AudioEffect>> createDefaultEffectChain(uint32_t sampleRate) {
    std::vector<std::unique_ptr<AudioEffect>> chain;
    chain.reserve(3);
    chain.push_back(std::make_unique<OverdriveEffect>(sampleRate));
    chain.push_back(std::make_unique<DelayEffect>(sampleRate));
    chain.push_back(std::make_unique<LowPassEffect>(sampleRate));
    //用vector组合挂到音轨后面，比写一堆失真吉他、延迟吉他子类省事太多
    return chain;
}

}
