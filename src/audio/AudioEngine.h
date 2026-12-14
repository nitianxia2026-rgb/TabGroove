#pragma once

#include "DataTypes.h"
#include "audio/AudioEffect.h"
#include "audio/Instrument.h"

#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <vector>

namespace tabgroove {

// 实时音频混音引擎（封装 miniaudio 后端，负责后台回调混音、节拍器、即时试听与精确采样播放头）
class AudioEngine {
public:
    explicit AudioEngine(uint32_t sampleRate = 44100);
    ~AudioEngine();

    AudioEngine(const AudioEngine&) = delete;
    AudioEngine& operator=(const AudioEngine&) = delete;

    // 同步最新曲谱快照（仅在轨道结构变化时在主线程重建发声体，绝不在音频线程分配内存）
    void updateSnapshot(std::shared_ptr<const SongSnapshot> snapshot);

    // 播放控制
    void play();
    void pause();
    void stop();
    void seek(int measureIdx, int slotIdx);

    // 实时单音试听（暂停/停止状态下同样即时发声）
    void previewStringNote(InstrumentKind kind, int midiNote, Articulation tech, int stringIdx,
                           bool overdrive, bool delay, bool lowPass);
    void previewDrumHit(DrumPiece piece, VelocityLevel vel);

    // 无锁读取精确采样播放头状态（供 UI 定时轮询刷新红线）
    PlayheadState getPlayhead() const;

    // 查询底层声卡是否成功打开（无声卡环境下自动 fail-soft 降级）
    bool isDeviceReady() const { return deviceReady_; }

    // 离线/单测专用：按实时音频回调路径渲染指定帧数，用于确定性验证实时混音与播放头推进
    void renderFramesForTest(float* outInterleavedStereo, uint32_t frameCount);

private:
    struct TrackRig {
        InstrumentKind kind = InstrumentKind::ElectricGuitar;
        std::unique_ptr<Instrument> instrument;
        std::vector<std::unique_ptr<AudioEffect>> effects;
        float panL = 0.707f;
        float panR = 0.707f;
    };

    struct RigSet {
        std::vector<TrackRig> tracks;
    };

    struct PreviewEvent {
        bool isDrum = false;
        InstrumentKind kind = InstrumentKind::ElectricGuitar;
        int midiNote = 60;
        Articulation tech = Articulation::Normal;
        int stringIdx = 0;
        bool overdrive = false;
        bool delay = false;
        bool lowPass = false;
        DrumPiece drumPiece = DrumPiece::Kick;
        VelocityLevel drumVel = VelocityLevel::Normal;
    };

    struct MetronomeVoice {
        bool active = false;
        double phase = 0.0;
        double phaseInc = 0.0;
        float amp = 0.0f;
        float decay = 0.995f;

        void trigger(bool accent, uint32_t sampleRate);
        float renderSample();
        void reset() { active = false; amp = 0.0f; }
    };

    static constexpr size_t kPreviewQueueCapacity = 32;

    struct DeviceHolder; // 隐藏 miniaudio ma_device 细节，避免污染头文件

    std::unique_ptr<RigSet> buildRigSet(const SongSnapshot& snapshot) const;
    bool rigMatchesSnapshot(const RigSet* rigs, const SongSnapshot& snapshot) const;
    void renderBlock(float* outInterleavedStereo, uint32_t frameCount);
    void triggerSlotLocked(const SongSnapshot& song, int globalSlot, double samplesPerSlot);
    void publishPlayheadLocked();
    void resetAllVoicesLocked();

    uint32_t sampleRate_ = 44100;
    bool deviceReady_ = false;
    std::unique_ptr<DeviceHolder> device_;

    // 音频回调与控制面的轻量同步互斥量（音频回调内仅使用 try_to_lock，绝不阻塞声卡线程）
    mutable std::mutex audioMutex_;
    std::shared_ptr<const SongSnapshot> activeSnapshot_;
    std::unique_ptr<RigSet> rigSet_;

    // 预分配的单音即时试听池（木吉他 / 电吉他 / 电贝斯 / 真鼓 + 电吉他效果链）
    std::array<std::unique_ptr<Instrument>, 4> previewInstruments_{};
    std::vector<std::unique_ptr<AudioEffect>> previewGuitarEffects_;
    std::array<PreviewEvent, kPreviewQueueCapacity> previewQueue_{};
    size_t previewReadIdx_ = 0;
    size_t previewWriteIdx_ = 0;
    size_t previewCount_ = 0;

    // 播放状态与精确采样时钟（均受 audioMutex_ 保护）
    bool isPlaying_ = false;
    double currentSlotPos_ = 0.0;
    int lastTriggeredSlot_ = -1;
    MetronomeVoice metronome_;

    // 无锁原子播放头镜像（供 UI 线程随时零锁读取）
    std::atomic<bool> atomicPlaying_{false};
    std::atomic<int> atomicMeasure_{0};
    std::atomic<int> atomicSlot_{0};
    std::atomic<float> atomicProgress_{0.0f};
};

} // namespace tabgroove
