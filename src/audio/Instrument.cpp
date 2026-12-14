#include "audio/Instrument.h"
#include "audio/WavReader.h"

#include <algorithm>
#include <cmath>

namespace tabgroove {

namespace {

constexpr float kPi = 3.14159265358979323846f;

double midiToHz(int midiNote) {
    return 440.0 * std::pow(2.0, (static_cast<double>(midiNote) - 69.0) / 12.0);
}

float velocityGain(VelocityLevel vel) {
    switch (vel) {
        case VelocityLevel::Ghost:  return 0.36f;
        case VelocityLevel::Normal: return 0.78f;
        case VelocityLevel::Accent: return 1.08f;
    }
    return 0.78f;
}

} // namespace

// ============================================================================
// KarplusStrongInstrument
// ============================================================================

KarplusStrongInstrument::KarplusStrongInstrument(uint32_t sampleRate, StringToneProfile profile)
    : sampleRate_(std::max<uint32_t>(8000, sampleRate)), profile_(profile) {}

float KarplusStrongInstrument::nextNoise() {
    // Xorshift32 确定性快速伪随机，音频回调安全且零系统调用
    rngState_ ^= rngState_ << 13;
    rngState_ ^= rngState_ >> 17;
    rngState_ ^= rngState_ << 5;
    return (static_cast<float>(rngState_ & 0xFFFFu) / 32767.5f) - 1.0f;
}

void KarplusStrongInstrument::triggerStringNote(int midiNote, int durationSamples,
                                                Articulation tech, int stringIdx) {
    const int clampedMidi = std::clamp(midiNote, 24, 96);
    const double targetFreqHz = midiToHz(clampedMidi);
    const double targetDelay = std::clamp(
        static_cast<double>(sampleRate_) / targetFreqHz,
        16.0, static_cast<double>(kMaxDelayLine - 4));
    const int slideDuration = std::max(1, static_cast<int>(sampleRate_ * 0.085)); // 85ms 真实手指滑品时间

    // 0. 同弦连音滑音（Legato Slide，例如 1/2）：若同一根弦上已有正在振动的音，不重新拨弦，直接平滑改变弦长滑向目标音高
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
            }
        }
    }

    // 1. 同弦单音截断：让同一根弦上正在发声的旧复音快速平滑淡出（3ms，防爆音）
    const int quickFade = std::max(1, static_cast<int>(sampleRate_ * 0.003));
    if (stringIdx >= 0) {
        for (auto& v : voices_) {
            if (v.active && v.stringIdx == stringIdx && !v.releasing) {
                v.releasing = true;
                v.totalReleaseSamples = quickFade;
                v.releaseSamples = quickFade;
            }
        }
    }

    // 2. 分配空闲复音（若全满则抢占最早进入释放或剩余最短的复音）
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
    }

    // 独立滑入音符（如 /3）：从低两品(midiNote - 2)起音，85ms 内平滑缩短弦长并稳稳落在目标品位
    double startDelay = targetDelay;
    if (tech == Articulation::Slide) {
        const int startMidi = std::max(24, clampedMidi - 2);
        startDelay = std::clamp(
            static_cast<double>(sampleRate_) / midiToHz(startMidi),
            16.0, static_cast<double>(kMaxDelayLine - 4));
    }

    const size_t initLen = std::clamp<size_t>(
        static_cast<size_t>(std::ceil(startDelay)) + 2, 16, kMaxDelayLine - 1);

    Voice& v = *chosen;
    v.active = true;
    v.stringIdx = stringIdx;
    v.line.fill(0.0f);
    v.writePos = initLen % kMaxDelayLine;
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

    // 3. 演奏技法参数映射
    v.decay = profile_.baseDecay;
    v.alpha = profile_.loopAlpha;
    v.gain = profile_.outputGain;
    v.remainingSamples = std::max(static_cast<int>(sampleRate_ * 0.05), durationSamples);

    if (tech == Articulation::PalmMute) {
        v.decay = profile_.palmMuteDecay;
        v.alpha = profile_.palmMuteAlpha;
        v.remainingSamples = std::min(v.remainingSamples, static_cast<int>(sampleRate_ * 0.14));
        v.gain = profile_.outputGain * 1.15f; // 闷音加一点拨片冲击力
    } else if (tech == Articulation::LetRing) {
        v.decay = profile_.letRingDecay;
        v.remainingSamples = std::max(v.remainingSamples, static_cast<int>(sampleRate_ * 1.8));
    }

    // 4. 用带拨片位置梳状滤波的噪声激发延迟线（消除生硬白噪声，模拟拨片离琴桥约 1/5 处拨弦）
    const size_t pickOffset = std::max<size_t>(1, initLen / 5);
    float smooth = 0.0f;
    const float exciteAlpha = (tech == Articulation::PalmMute) ? 0.35f : 0.72f;
    for (size_t i = 0; i < initLen; ++i) {
        const float raw = nextNoise();
        smooth += exciteAlpha * (raw - smooth);
        v.line[i] = smooth;
    }
    for (size_t i = initLen; i > pickOffset; --i) {
        v.line[i - 1] -= 0.55f * v.line[i - 1 - pickOffset];
    }
    // 去直流偏置
    float mean = 0.0f;
    for (size_t i = 0; i < initLen; ++i) mean += v.line[i];
    mean /= static_cast<float>(initLen);
    for (size_t i = 0; i < initLen; ++i) v.line[i] -= mean;
}

float KarplusStrongInstrument::renderSample() {
    float mix = 0.0f;
    for (auto& v : voices_) {
        if (!v.active) continue;

        // 平滑更新可变小数延迟长度（滑音期间逐采样平滑缩短/拉长有效弦长）
        if (v.slideSamplesLeft > 0) {
            v.currentDelay += v.slideDelayStep;
            --v.slideSamplesLeft;
            if (v.slideSamplesLeft == 0) {
                v.currentDelay = v.targetDelay;
            }
        }

        // 固定写指针步进 + 可变小数读偏移，彻底避免跳格写回导致的杂音与跑调
        double readPos = static_cast<double>(v.writePos) - v.currentDelay;
        while (readPos < 0.0) {
            readPos += static_cast<double>(kMaxDelayLine);
        }
        const size_t idx0 = static_cast<size_t>(readPos) % kMaxDelayLine;
        const size_t idx1 = (idx0 + 1) % kMaxDelayLine;
        const float frac = static_cast<float>(readPos - std::floor(readPos));
        const float current = v.line[idx0] * (1.0f - frac) + v.line[idx1] * frac;

        // Karplus-Strong 一阶阻尼低通反馈，严格按 writePos 顺序写回
        v.lpState = v.alpha * current + (1.0f - v.alpha) * v.lpState;
        const float nextVal = v.lpState * v.decay;
        v.line[v.writePos] = nextVal;
        v.writePos = (v.writePos + 1) % kMaxDelayLine;
        ++v.samplesRendered;

        // 轻量琴体低频温暖共振
        v.bodyLp += 0.06f * (current - v.bodyLp);
        float out = (current + profile_.bodyWarmth * v.bodyLp) * v.gain;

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

// ============================================================================
// Concrete String Instruments
// ============================================================================

AcousticGuitarInstrument::AcousticGuitarInstrument(uint32_t sampleRate)
    : KarplusStrongInstrument(sampleRate, StringToneProfile{
          /*baseDecay*/ 0.9965f,
          /*loopAlpha*/ 0.56f,
          /*palmMuteDecay*/ 0.925f,
          /*palmMuteAlpha*/ 0.22f,
          /*letRingDecay*/ 0.9986f,
          /*bodyWarmth*/ 0.22f,
          /*outputGain*/ 0.72f
      }) {}

ElectricGuitarInstrument::ElectricGuitarInstrument(uint32_t sampleRate)
    : KarplusStrongInstrument(sampleRate, StringToneProfile{
          /*baseDecay*/ 0.9972f,
          /*loopAlpha*/ 0.64f,
          /*palmMuteDecay*/ 0.915f,
          /*palmMuteAlpha*/ 0.18f,
          /*letRingDecay*/ 0.9988f,
          /*bodyWarmth*/ 0.08f,
          /*outputGain*/ 0.78f
      }) {}

ElectricBassInstrument::ElectricBassInstrument(uint32_t sampleRate)
    : KarplusStrongInstrument(sampleRate, StringToneProfile{
          /*baseDecay*/ 0.9970f,
          /*loopAlpha*/ 0.34f,
          /*palmMuteDecay*/ 0.930f,
          /*palmMuteAlpha*/ 0.14f,
          /*letRingDecay*/ 0.9985f,
          /*bodyWarmth*/ 0.30f,
          /*outputGain*/ 0.58f // 浑厚但克制，不盖过电吉他
      }) {}

// ============================================================================
// DrumKitInstrument
// ============================================================================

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
    // 闭镲物理细节（Choke）：敲下闭镲时立即在 10ms 内截断所有正在发声的开镲
    if (piece == DrumPiece::ClosedHiHat) {
        const int chokeLen = std::max(1, static_cast<int>(sampleRate_ * 0.010));
        for (auto& v : voices_) {
            if (v.active && v.piece == DrumPiece::OpenHiHat && !v.choking) {
                v.choking = true;
                v.totalChokeSamples = chokeLen;
                v.chokeSamplesLeft = chokeLen;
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

// ============================================================================
// Factory
// ============================================================================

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

} // namespace tabgroove
