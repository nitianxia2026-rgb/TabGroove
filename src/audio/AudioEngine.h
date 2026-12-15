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

class AudioEngine {
//实时音频引擎，底层包着miniaudio声卡回调，管播音、节拍器、单音试听和播放头
public:
    explicit AudioEngine(uint32_t sampleRate = 44100);
    ~AudioEngine();

    AudioEngine(const AudioEngine&) = delete;
    AudioEngine& operator=(const AudioEngine&) = delete;

    void updateSnapshot(std::shared_ptr<const SongSnapshot> snapshot);
    //主线程把最新曲谱快照同步进来，只有轨道数量或类型变了才重建发声体

    void play();
    void pause();
    void stop();
    void seek(int measureIdx, int slotIdx);

    void previewStringNote(InstrumentKind kind, int midiNote, Articulation tech, int stringIdx,
                           bool overdrive, bool delay, bool lowPass);
    void previewDrumHit(DrumPiece piece, VelocityLevel vel);
    //单音试听接口，暂停或停止状态下点谱面一样立刻出声

    PlayheadState getPlayhead() const;
    //无锁读播放头位置，ui定时器每30ms来问一次画红线

    bool isDeviceReady() const { return deviceReady_; }

    void renderFramesForTest(float* outInterleavedStereo, uint32_t frameCount);
    //专门给命令行测试用的，直接跑一遍音频回调逻辑检查波形和播放头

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

    struct DeviceHolder;
    //把miniaudio的ma_device藏在cpp里，省得头文件被污染

    std::unique_ptr<RigSet> buildRigSet(const SongSnapshot& snapshot) const;
    bool rigMatchesSnapshot(const RigSet* rigs, const SongSnapshot& snapshot) const;
    void renderBlock(float* outInterleavedStereo, uint32_t frameCount);
    void triggerSlotLocked(const SongSnapshot& song, int globalSlot, double samplesPerSlot);
    void publishPlayheadLocked();
    void resetAllVoicesLocked();

    uint32_t sampleRate_ = 44100;
    bool deviceReady_ = false;
    std::unique_ptr<DeviceHolder> device_;

    mutable std::mutex audioMutex_;
    //控制面和音频回调共用的锁，音频线程里只用try_to_lock，拿不到就静音绝不卡声卡
    std::shared_ptr<const SongSnapshot> activeSnapshot_;
    std::unique_ptr<RigSet> rigSet_;

    std::array<std::unique_ptr<Instrument>, 4> previewInstruments_{};
    std::vector<std::unique_ptr<AudioEffect>> previewGuitarEffects_;
    std::array<PreviewEvent, kPreviewQueueCapacity> previewQueue_{};
    //提前建好的单音试听池和固定大小环形队列，播音的时候不用动态扩容
    size_t previewReadIdx_ = 0;
    size_t previewWriteIdx_ = 0;
    size_t previewCount_ = 0;

    bool isPlaying_ = false;
    double currentSlotPos_ = 0.0;
    int lastTriggeredSlot_ = -1;
    MetronomeVoice metronome_;

    std::atomic<bool> atomicPlaying_{false};
    std::atomic<int> atomicMeasure_{0};
    std::atomic<int> atomicSlot_{0};
    std::atomic<float> atomicProgress_{0.0f};
    //播放头的原子镜像，给ui线程直接读，省去加锁
};

}
