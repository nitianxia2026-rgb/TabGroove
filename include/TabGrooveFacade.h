#pragma once
#include "DataTypes.h"
#include <functional>
#include <memory>

namespace tabgroove {

class TabGrooveFacade {
public:
    TabGrooveFacade();
    ~TabGrooveFacade();

    // 1. 只读快照与撤销状态（写时复制快照，UI 线程随时无锁安全读取）
    std::shared_ptr<const SongSnapshot> getSnapshot() const;
    bool canUndo() const;
    bool canRedo() const;

    // 2. 曲谱结构与音符编辑（自动加锁、入撤销栈、更新快照并在主线程触发 onSongChanged）
    void setTitle(const std::string& utf8Title);
    void setBpm(int bpm);
    void setTimeSignature(int beatsPerBar); // 仅接受 4 或 3

    int  addTrack(InstrumentKind kind, const std::string& utf8Name); // 返回新轨道索引
    void removeTrack(int trackIdx);         // 若只剩 1 条轨则安全忽略
    void addMeasure();
    void removeLastMeasure();               // 若只剩 1 小节则安全忽略

    void setStringNote(int trackIdx, int measureIdx, int slotIdx, int stringIdx,
                       int fret, int durationSteps, Articulation tech);
    void clearStringNote(int trackIdx, int measureIdx, int slotIdx, int stringIdx);

    void setDrumHit(int trackIdx, int measureIdx, int slotIdx, DrumPiece piece, VelocityLevel vel);
    void clearDrumHit(int trackIdx, int measureIdx, int slotIdx, DrumPiece piece);
    void clearDrumMeasure(int trackIdx, int measureIdx);

    // 混音参数（实时生效，不入撤销栈，避免拖动滑块污染撤销历史）
    void setTrackVolume(int trackIdx, float volume0To1);
    void setTrackMute(int trackIdx, bool muted);
    void setTrackSolo(int trackIdx, bool soloed);
    void setTrackEffect(int trackIdx, EffectKind effect, bool enabled);

    void undo();
    void redo();

    // 3. 播放控制与单音即时试听
    void play();
    void pause();
    void stop();
    void seek(int measureIdx, int slotIdx);
    void setMetronomeEnabled(bool enabled);
    PlayheadState getPlayhead() const;

    void previewStringNote(int trackIdx, int stringIdx, int fret, Articulation tech);
    void previewDrumHit(DrumPiece piece, VelocityLevel vel);

    // 4. 文件与预设（所有路径传 UTF-8 std::string，内部经 std::filesystem::u8path 处理）
    void   newProject();
    Result loadDemo(int demoIndex); // 0: Rock Riff, 1: Funk Groove
    Result loadProjectJson(const std::string& utf8Path);
    Result saveProjectJson(const std::string& utf8Path);
    Result exportWav(const std::string& utf8Path);
    Result exportMidi(const std::string& utf8Path);

    // 5. 主线程变更通知回调（仅在主线程同步编辑/加载结束时调用，绝不从音频线程回调）
    void setOnSongChanged(std::function<void()> callback);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_; // PImpl 隐藏所有内部模型/音频实现，UI 彻底免受引擎改动影响
};

} // namespace tabgroove
