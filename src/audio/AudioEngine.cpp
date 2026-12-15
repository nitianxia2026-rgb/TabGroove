#include "audio/AudioEngine.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#if defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wunused-function"
#pragma clang diagnostic ignored "-Wunused-parameter"
#pragma clang diagnostic ignored "-Wmissing-field-initializers"
#pragma clang diagnostic ignored "-Wsign-compare"
#elif defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#pragma GCC diagnostic ignored "-Wsign-compare"
#elif defined(_MSC_VER)
#pragma warning(push, 0)
#endif

#define MA_NO_DECODING
#define MA_NO_ENCODING
#define MA_NO_GENERATION
#define MA_NO_ENGINE
#define MA_NO_NODE_GRAPH
#define MINIAUDIO_IMPLEMENTATION
#include "miniaudio.h"
//只启用最基础的声卡播放功能，把编解码和节点图关掉编译快很多

#if defined(__clang__)
#pragma clang diagnostic pop
#elif defined(__GNUC__)
#pragma GCC diagnostic pop
#elif defined(_MSC_VER)
#pragma warning(pop)
#endif

namespace tabgroove {

namespace {

constexpr double kTwoPi = 6.28318530717958647692;
constexpr float kQuarterPi = 0.78539816339744830962f;

size_t kindToPreviewIndex(InstrumentKind kind) {
    switch (kind) {
        case InstrumentKind::AcousticGuitar: return 0;
        case InstrumentKind::ElectricGuitar: return 1;
        case InstrumentKind::ElectricBass:   return 2;
        case InstrumentKind::DrumKit:        return 3;
    }
    return 1;
}

float panForTrack(InstrumentKind kind, size_t trackIndex) {
    if (kind == InstrumentKind::ElectricBass || kind == InstrumentKind::DrumKit) {
        return 0.0f;
    }
    return (trackIndex % 2 == 0) ? -0.18f : 0.18f;
    //贝斯和鼓放中间，吉他稍微往左右错开一点听起来更宽
}

void syncEffectChainFlags(std::vector<std::unique_ptr<AudioEffect>>& effects,
                          bool overdrive, bool delay, bool lowPass) {
    for (auto& fx : effects) {
        switch (fx->kind()) {
            case EffectKind::Overdrive: fx->setEnabled(overdrive); break;
            case EffectKind::Delay:     fx->setEnabled(delay); break;
            case EffectKind::LowPass:   fx->setEnabled(lowPass); break;
        }
    }
}

}

struct AudioEngine::DeviceHolder {
    ma_device device{};
    bool initialized = false;
};

//////////节拍器发声

void AudioEngine::MetronomeVoice::trigger(bool accent, uint32_t sampleRate) {
    const double sr = static_cast<double>(std::max<uint32_t>(8000, sampleRate));
    const double freq = accent ? 1560.0 : 1040.0;
    phase = 0.0;
    phaseInc = kTwoPi * freq / sr;
    amp = accent ? 0.55f : 0.34f;
    const double decayMs = accent ? 28.0 : 20.0;
    decay = static_cast<float>(std::exp(-4.5 / (decayMs * 0.001 * sr)));
    //小节第一拍音高高一点、响一点，其余拍轻一点，衰减都很短听着干脆
    active = true;
}

float AudioEngine::MetronomeVoice::renderSample() {
    if (!active) return 0.0f;
    const float out = static_cast<float>(std::sin(phase)) * amp;
    phase += phaseInc;
    if (phase >= kTwoPi) {
        phase -= kTwoPi;
    }
    amp *= decay;
    if (amp < 1e-4f) {
        active = false;
        amp = 0.0f;
    }
    return out;
}

/////////////引擎构造与析构

AudioEngine::AudioEngine(uint32_t sampleRate)
    : sampleRate_(std::max<uint32_t>(8000, sampleRate)),
      device_(std::make_unique<DeviceHolder>()) {
    previewInstruments_[0] = createInstrument(InstrumentKind::AcousticGuitar, sampleRate_);
    previewInstruments_[1] = createInstrument(InstrumentKind::ElectricGuitar, sampleRate_);
    previewInstruments_[2] = createInstrument(InstrumentKind::ElectricBass, sampleRate_);
    previewInstruments_[3] = createInstrument(InstrumentKind::DrumKit, sampleRate_);
    previewGuitarEffects_ = createDefaultEffectChain(sampleRate_);
    //先把4种试听乐器和电吉他效果链建好，后面点谱面就能直接响

    ma_device_config config = ma_device_config_init(ma_device_type_playback);
    config.playback.format = ma_format_f32;
    config.playback.channels = 2;
    config.sampleRate = sampleRate_;
    config.pUserData = this;
    config.dataCallback = [](ma_device* pDevice, void* pOutput, const void*, ma_uint32 frameCount) {
        auto* engine = static_cast<AudioEngine*>(pDevice->pUserData);
        if (!engine || !pOutput) return;
        engine->renderBlock(static_cast<float*>(pOutput), static_cast<uint32_t>(frameCount));
        //声卡每隔几毫秒就会来调一次这个lambda要音频数据
    };

    if (ma_device_init(nullptr, &config, &device_->device) == MA_SUCCESS) {
        device_->initialized = true;
        if (ma_device_start(&device_->device) == MA_SUCCESS) {
            deviceReady_ = true;
            //如果机器没插声卡或者权限受限，deviceReady保持false，程序照样能跑不崩
        }
    }
}

AudioEngine::~AudioEngine() {
    if (device_ && device_->initialized) {
        ma_device_uninit(&device_->device);
        //析构时必须先把声卡线程彻底停掉，再让后面的成员析构，不然回调会访问野指针
        device_->initialized = false;
        deviceReady_ = false;
    }
}

//////////快照同步与播放控制

std::unique_ptr<AudioEngine::RigSet> AudioEngine::buildRigSet(const SongSnapshot& snapshot) const {
    auto rigs = std::make_unique<RigSet>();
    rigs->tracks.reserve(snapshot.tracks.size());
    for (size_t i = 0; i < snapshot.tracks.size(); ++i) {
        const auto& t = snapshot.tracks[i];
        TrackRig rig;
        rig.kind = t.kind;
        rig.instrument = createInstrument(t.kind, sampleRate_);
        rig.effects = createDefaultEffectChain(sampleRate_);
        syncEffectChainFlags(rig.effects, t.overdriveEnabled, t.delayEnabled, t.lowPassEnabled);

        const float pan = panForTrack(t.kind, i);
        const float angle = (pan + 1.0f) * kQuarterPi;
        rig.panL = std::cos(angle);
        rig.panR = std::sin(angle);
        rigs->tracks.push_back(std::move(rig));
    }
    return rigs;
}

bool AudioEngine::rigMatchesSnapshot(const RigSet* rigs, const SongSnapshot& snapshot) const {
    if (!rigs || rigs->tracks.size() != snapshot.tracks.size()) {
        return false;
    }
    for (size_t i = 0; i < snapshot.tracks.size(); ++i) {
        if (rigs->tracks[i].kind != snapshot.tracks[i].kind) {
            return false;
        }
    }
    return true;
}

void AudioEngine::updateSnapshot(std::shared_ptr<const SongSnapshot> snapshot) {
    if (!snapshot) return;

    bool needsRebuild = false;
    {
        std::lock_guard<std::mutex> lock(audioMutex_);
        needsRebuild = !rigMatchesSnapshot(rigSet_.get(), *snapshot);
    }

    std::unique_ptr<RigSet> newRig;
    if (needsRebuild) {
        newRig = buildRigSet(*snapshot);
        //轨道变了才重建发声体，而且在锁外的主线程建好，不卡音频线程也不重复读鼓wav
    }

    std::shared_ptr<const SongSnapshot> oldSnapshot;
    std::unique_ptr<RigSet> oldRig;
    {
        std::lock_guard<std::mutex> lock(audioMutex_);
        oldSnapshot = std::move(activeSnapshot_);
        activeSnapshot_ = std::move(snapshot);
        if (newRig) {
            oldRig = std::move(rigSet_);
            rigSet_ = std::move(newRig);
        }
        //锁里只做指针交换，旧对象移到外面的局部变量，出了大括号在主线程安全析构

        const int slotsPerBar = std::max(1, activeSnapshot_->slotsPerBar);
        const double totalSlots = static_cast<double>(std::max(1, activeSnapshot_->measureCount) * slotsPerBar);
        if (currentSlotPos_ >= totalSlots) {
            currentSlotPos_ = 0.0;
            lastTriggeredSlot_ = -1;
            isPlaying_ = false;
        }
        publishPlayheadLocked();
    }
}

void AudioEngine::play() {
    std::lock_guard<std::mutex> lock(audioMutex_);
    if (!activeSnapshot_) return;
    const int slotsPerBar = std::max(1, activeSnapshot_->slotsPerBar);
    const double totalSlots = static_cast<double>(std::max(1, activeSnapshot_->measureCount) * slotsPerBar);
    if (currentSlotPos_ >= totalSlots) {
        currentSlotPos_ = 0.0;
        lastTriggeredSlot_ = -1;
    }
    isPlaying_ = true;
    publishPlayheadLocked();
}

void AudioEngine::pause() {
    std::lock_guard<std::mutex> lock(audioMutex_);
    isPlaying_ = false;
    publishPlayheadLocked();
}

void AudioEngine::stop() {
    std::lock_guard<std::mutex> lock(audioMutex_);
    isPlaying_ = false;
    currentSlotPos_ = 0.0;
    lastTriggeredSlot_ = -1;
    resetAllVoicesLocked();
    publishPlayheadLocked();
}

void AudioEngine::seek(int measureIdx, int slotIdx) {
    std::lock_guard<std::mutex> lock(audioMutex_);
    if (!activeSnapshot_) return;
    const int maxMeasure = std::max(0, activeSnapshot_->measureCount - 1);
    const int maxSlot = std::max(0, activeSnapshot_->slotsPerBar - 1);
    const int m = std::clamp(measureIdx, 0, maxMeasure);
    const int s = std::clamp(slotIdx, 0, maxSlot);
    currentSlotPos_ = static_cast<double>(m * activeSnapshot_->slotsPerBar + s);
    lastTriggeredSlot_ = static_cast<int>(currentSlotPos_) - 1;
    //把上次触发槽位设成当前槽位减1，确保跳转过去这一拍的音符能马上响
    resetAllVoicesLocked();
    publishPlayheadLocked();
}

void AudioEngine::previewStringNote(InstrumentKind kind, int midiNote, Articulation tech, int stringIdx,
                                    bool overdrive, bool delay, bool lowPass) {
    std::lock_guard<std::mutex> lock(audioMutex_);
    if (previewCount_ >= kPreviewQueueCapacity) {
        return;
        //试听队列满了就直接丢掉，不动态扩容
    }
    PreviewEvent ev;
    ev.isDrum = false;
    ev.kind = kind;
    ev.midiNote = midiNote;
    ev.tech = tech;
    ev.stringIdx = stringIdx;
    ev.overdrive = overdrive;
    ev.delay = delay;
    ev.lowPass = lowPass;
    previewQueue_[previewWriteIdx_] = ev;
    previewWriteIdx_ = (previewWriteIdx_ + 1) % kPreviewQueueCapacity;
    ++previewCount_;
}

void AudioEngine::previewDrumHit(DrumPiece piece, VelocityLevel vel) {
    std::lock_guard<std::mutex> lock(audioMutex_);
    if (previewCount_ >= kPreviewQueueCapacity) {
        return;
    }
    PreviewEvent ev;
    ev.isDrum = true;
    ev.drumPiece = piece;
    ev.drumVel = vel;
    previewQueue_[previewWriteIdx_] = ev;
    previewWriteIdx_ = (previewWriteIdx_ + 1) % kPreviewQueueCapacity;
    ++previewCount_;
}

PlayheadState AudioEngine::getPlayhead() const {
    PlayheadState st;
    st.isPlaying = atomicPlaying_.load(std::memory_order_relaxed);
    st.currentMeasure = atomicMeasure_.load(std::memory_order_relaxed);
    st.currentSlot = atomicSlot_.load(std::memory_order_relaxed);
    st.slotProgress = atomicProgress_.load(std::memory_order_relaxed);
    return st;
}

void AudioEngine::renderFramesForTest(float* outInterleavedStereo, uint32_t frameCount) {
    if (!outInterleavedStereo || frameCount == 0) return;
    renderBlock(outInterleavedStereo, frameCount);
}

void AudioEngine::resetAllVoicesLocked() {
    if (rigSet_) {
        for (auto& rig : rigSet_->tracks) {
            if (rig.instrument) rig.instrument->reset();
            for (auto& fx : rig.effects) {
                if (fx) fx->reset();
            }
        }
    }
    metronome_.reset();
}

void AudioEngine::publishPlayheadLocked() {
    if (!activeSnapshot_) {
        atomicPlaying_.store(false, std::memory_order_relaxed);
        atomicMeasure_.store(0, std::memory_order_relaxed);
        atomicSlot_.store(0, std::memory_order_relaxed);
        atomicProgress_.store(0.0f, std::memory_order_relaxed);
        return;
    }

    const int slotsPerBar = std::max(1, activeSnapshot_->slotsPerBar);
    const int totalSlots = std::max(1, activeSnapshot_->measureCount * slotsPerBar);
    const double clampedPos = std::clamp(currentSlotPos_, 0.0, static_cast<double>(totalSlots) - 1e-6);
    const int wholeSlot = std::clamp(static_cast<int>(std::floor(clampedPos)), 0, totalSlots - 1);

    atomicPlaying_.store(isPlaying_, std::memory_order_relaxed);
    atomicMeasure_.store(wholeSlot / slotsPerBar, std::memory_order_relaxed);
    atomicSlot_.store(wholeSlot % slotsPerBar, std::memory_order_relaxed);
    atomicProgress_.store(static_cast<float>(clampedPos - std::floor(clampedPos)), std::memory_order_relaxed);
}

////////////////实时混音主循环

void AudioEngine::triggerSlotLocked(const SongSnapshot& song, int globalSlot, double samplesPerSlot) {
    if (!rigSet_) return;
    const int slotsPerBar = std::max(1, song.slotsPerBar);
    const int measureIdx = globalSlot / slotsPerBar;
    const int slotIdx = globalSlot % slotsPerBar;

    if (song.metronomeEnabled && (slotIdx % 4 == 0)) {
        metronome_.trigger(slotIdx == 0, sampleRate_);
        //每4个十六分槽是一拍，第0槽是强拍，其余是弱拍
    }

    const size_t trackCount = std::min(song.tracks.size(), rigSet_->tracks.size());
    for (size_t ti = 0; ti < trackCount; ++ti) {
        const auto& t = song.tracks[ti];
        auto& rig = rigSet_->tracks[ti];
        if (!rig.instrument) continue;

        if (t.kind == InstrumentKind::DrumKit) {
            if (measureIdx < static_cast<int>(t.drumMeasures.size())) {
                const auto& slotHits = t.drumMeasures[static_cast<size_t>(measureIdx)].slotHits;
                if (slotIdx < static_cast<int>(slotHits.size())) {
                    for (const auto& hit : slotHits[static_cast<size_t>(slotIdx)]) {
                        rig.instrument->triggerDrumHit(hit.piece, hit.velocity);
                    }
                }
            }
        } else {
            if (measureIdx < static_cast<int>(t.stringMeasures.size())) {
                const auto& notesGrid = t.stringMeasures[static_cast<size_t>(measureIdx)].notes;
                for (int sIdx = 0; sIdx < t.stringCount &&
                                   sIdx < static_cast<int>(notesGrid.size()) &&
                                   sIdx < static_cast<int>(t.tuningMidi.size()); ++sIdx) {
                    const auto& row = notesGrid[static_cast<size_t>(sIdx)];
                    if (slotIdx < static_cast<int>(row.size())) {
                        const auto& n = row[static_cast<size_t>(slotIdx)];
                        if (n.fret >= 0) {
                            const int midi = t.tuningMidi[static_cast<size_t>(sIdx)] + n.fret;
                            const int durSamples = static_cast<int>(
                                std::max(1, n.durationSteps) * samplesPerSlot);
                            rig.instrument->triggerStringNote(midi, durSamples, n.articulation, sIdx);
                        }
                    }
                }
            }
        }
    }
}

void AudioEngine::renderBlock(float* outInterleavedStereo, uint32_t frameCount) {
    std::unique_lock<std::mutex> lock(audioMutex_, std::try_to_lock);
    if (!lock.owns_lock()) {
        std::memset(outInterleavedStereo, 0, static_cast<size_t>(frameCount) * 2 * sizeof(float));
        return;
        //万一主线程正好在换指针，直接吐一段静音过去，绝不能死等卡住声卡
    }

    while (previewCount_ > 0) {
        const PreviewEvent ev = previewQueue_[previewReadIdx_];
        previewReadIdx_ = (previewReadIdx_ + 1) % kPreviewQueueCapacity;
        --previewCount_;

        if (ev.isDrum) {
            if (previewInstruments_[3]) {
                previewInstruments_[3]->triggerDrumHit(ev.drumPiece, ev.drumVel);
            }
        } else {
            const size_t idx = kindToPreviewIndex(ev.kind);
            if (previewInstruments_[idx]) {
                const int previewDurSamples = static_cast<int>(sampleRate_ * 0.65);
                previewInstruments_[idx]->triggerStringNote(ev.midiNote, previewDurSamples, ev.tech, ev.stringIdx);
            }
            if (ev.kind == InstrumentKind::ElectricGuitar) {
                syncEffectChainFlags(previewGuitarEffects_, ev.overdrive, ev.delay, ev.lowPass);
            }
        }
        //先把环形队列里的单音试听请求消费完
    }

    const SongSnapshot* song = activeSnapshot_.get();
    bool anySolo = false;
    size_t trackCount = 0;
    double samplesPerSlot = 1.0;
    double slotsPerSample = 0.0;
    int totalSlots = 0;

    if (song && rigSet_) {
        trackCount = std::min(song->tracks.size(), rigSet_->tracks.size());
        for (size_t i = 0; i < trackCount; ++i) {
            if (song->tracks[i].soloed) {
                anySolo = true;
            }
            syncEffectChainFlags(rigSet_->tracks[i].effects,
                                 song->tracks[i].overdriveEnabled,
                                 song->tracks[i].delayEnabled,
                                 song->tracks[i].lowPassEnabled);
        }
        const int bpm = std::clamp(song->bpm, 40, 240);
        samplesPerSlot = (15.0 / static_cast<double>(bpm)) * static_cast<double>(sampleRate_);
        slotsPerSample = 1.0 / samplesPerSlot;
        totalSlots = std::max(1, song->measureCount * std::max(1, song->slotsPerBar));
    }

    for (uint32_t frame = 0; frame < frameCount; ++frame) {
        float mixL = 0.0f;
        float mixR = 0.0f;

        if (isPlaying_ && song && rigSet_) {
            const int curSlot = static_cast<int>(std::floor(currentSlotPos_));
            if (curSlot > lastTriggeredSlot_ && curSlot < totalSlots) {
                triggerSlotLocked(*song, curSlot, samplesPerSlot);
                lastTriggeredSlot_ = curSlot;
            }

            for (size_t i = 0; i < trackCount; ++i) {
                const auto& t = song->tracks[i];
                auto& rig = rigSet_->tracks[i];
                const bool audible = anySolo ? t.soloed : !t.muted;
                if (!audible || !rig.instrument) continue;

                float sample = rig.instrument->renderSample();
                for (auto& fx : rig.effects) {
                    sample = fx->processSample(sample);
                }
                sample *= std::clamp(t.volume, 0.0f, 1.0f);
                mixL += sample * rig.panL;
                mixR += sample * rig.panR;
            }

            const float click = metronome_.renderSample();
            mixL += click * 0.707f;
            mixR += click * 0.707f;

            currentSlotPos_ += slotsPerSample;
            if (currentSlotPos_ >= static_cast<double>(totalSlots)) {
                isPlaying_ = false;
                currentSlotPos_ = 0.0;
                lastTriggeredSlot_ = -1;
                //播完最后一小节自动停住归零
            }
        }

        float previewMix = 0.0f;
        for (size_t pi = 0; pi < previewInstruments_.size(); ++pi) {
            if (!previewInstruments_[pi]) continue;
            float ps = previewInstruments_[pi]->renderSample();
            if (pi == 1) {
                for (auto& fx : previewGuitarEffects_) {
                    ps = fx->processSample(ps);
                }
            }
            previewMix += ps * 0.75f;
        }
        mixL += previewMix * 0.707f;
        mixR += previewMix * 0.707f;
        //把单音试听混进来，所以停着播的时候点谱面也会响

        if (!std::isfinite(mixL)) mixL = 0.0f;
        if (!std::isfinite(mixR)) mixR = 0.0f;
        outInterleavedStereo[frame * 2]     = std::tanh(mixL * 0.92f);
        outInterleavedStereo[frame * 2 + 1] = std::tanh(mixR * 0.92f);
        //防异常值和软限幅，免得声音叠太大炸麦
    }

    if (song) {
        publishPlayheadLocked();
    }
}

}
