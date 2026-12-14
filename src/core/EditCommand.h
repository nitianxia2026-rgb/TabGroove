#pragma once

#include "core/Track.h"

#include <functional>
#include <memory>
#include <string>
#include <vector>


/*
[子系统 B：Qt UI]
       │  ① 调命令（写）                ▲ ③ 拿只读快照（读，零锁不崩）
       ▼                                │
================ TabGrooveFacade (PImpl 编译防火墙) ================
       │                                │
       ▼ ② 封装为 EditCommand           │ ④ 每次改动后生成新快照
[CommandHistory 双栈] ──改──▶ [SongModel (Track 多态)] ──▶ shared_ptr<const SongSnapshot>
                                                               │
                                                               ▼ ⑤ 发声 / 导出
                                               [Instrument 多态] ──▶ [AudioEffect 效果器链] ──▶ WAV / 声卡
*/
namespace tabgroove {

// 命令模式抽象基类：所有可撤销编辑操作实现 execute() 与 undo()
class EditCommand {
public:
    virtual ~EditCommand() = default;
    // 返回 true 表示实际改变了曲谱状态，应压入撤销栈
    virtual bool execute(SongModel& song) = 0;
    virtual void undo(SongModel& song) = 0;
};

// 1. 弦乐写音符增量命令：仅保存该小节该弦的 1 行（12/16 格），精确可逆（含同弦截断恢复）
class SetStringNoteCommand final : public EditCommand {
public:
    SetStringNoteCommand(int trackIdx, int measureIdx, int slotIdx, int stringIdx,
                         int fret, int durationSteps, Articulation tech);
    bool execute(SongModel& song) override;
    void undo(SongModel& song) override;

private:
    int trackIdx_;
    int measureIdx_;
    int slotIdx_;
    int stringIdx_;
    int fret_;
    int durationSteps_;
    Articulation tech_;
    std::vector<StringNoteData> beforeRow_;
};

// 2. 弦乐删音符增量命令：仅保存被清空的单个音符
class ClearStringNoteCommand final : public EditCommand {
public:
    ClearStringNoteCommand(int trackIdx, int measureIdx, int slotIdx, int stringIdx);
    bool execute(SongModel& song) override;
    void undo(SongModel& song) override;

private:
    int trackIdx_;
    int measureIdx_;
    int slotIdx_;
    int stringIdx_;
    StringNoteData beforeNote_;
};

// 3. 鼓轨写鼓点增量命令：仅保存该时间槽的鼓件口袋（0..8 项），精确恢复开/闭镲互斥
class SetDrumHitCommand final : public EditCommand {
public:
    SetDrumHitCommand(int trackIdx, int measureIdx, int slotIdx,
                      DrumPiece piece, VelocityLevel vel);
    bool execute(SongModel& song) override;
    void undo(SongModel& song) override;

private:
    int trackIdx_;
    int measureIdx_;
    int slotIdx_;
    DrumPiece piece_;
    VelocityLevel vel_;
    std::vector<DrumHitData> beforeHits_;
};

// 4. 鼓轨删单件增量命令：仅保存该时间槽的鼓件口袋
class ClearDrumHitCommand final : public EditCommand {
public:
    ClearDrumHitCommand(int trackIdx, int measureIdx, int slotIdx, DrumPiece piece);
    bool execute(SongModel& song) override;
    void undo(SongModel& song) override;

private:
    int trackIdx_;
    int measureIdx_;
    int slotIdx_;
    DrumPiece piece_;
    std::vector<DrumHitData> beforeHits_;
};

// 5. 鼓轨清整小节增量命令：仅保存该小节的 DrumMeasureData
class ClearDrumMeasureCommand final : public EditCommand {
public:
    ClearDrumMeasureCommand(int trackIdx, int measureIdx);
    bool execute(SongModel& song) override;
    void undo(SongModel& song) override;

private:
    int trackIdx_;
    int measureIdx_;
    DrumMeasureData beforeMeasure_;
};

// 6. BPM 修改增量命令
class SetBpmCommand final : public EditCommand {
public:
    explicit SetBpmCommand(int newBpm);
    bool execute(SongModel& song) override;
    void undo(SongModel& song) override;

private:
    int newBpm_;
    int oldBpm_ = 120;
};

// 7. 曲名修改增量命令
class SetTitleCommand final : public EditCommand {
public:
    explicit SetTitleCommand(std::string newTitle);
    bool execute(SongModel& song) override;
    void undo(SongModel& song) override;

private:
    std::string newTitle_;
    std::string oldTitle_;
};

// 8. 低频结构变更命令（增删轨、增减小节、切拍号）：通用快照兜底，避免十余个样板类
class SongStructureCommand final : public EditCommand {
public:
    explicit SongStructureCommand(std::function<void(SongModel&)> action);
    bool execute(SongModel& song) override;
    void undo(SongModel& song) override;

private:
    std::function<void(SongModel&)> action_;
    SongModel before_;
};

// 命令历史管理器：维护 Undo/Redo 多态命令双栈（默认上限 100 步）
class CommandHistory {
public:
    explicit CommandHistory(size_t maxDepth = 100);

    bool execute(std::unique_ptr<EditCommand> cmd, SongModel& song);
    bool undo(SongModel& song);
    bool redo(SongModel& song);

    bool canUndo() const { return !undoStack_.empty(); }
    bool canRedo() const { return !redoStack_.empty(); }
    void clear();

private:
    size_t maxDepth_;
    std::vector<std::unique_ptr<EditCommand>> undoStack_;
    std::vector<std::unique_ptr<EditCommand>> redoStack_;
};

} // namespace tabgroove
