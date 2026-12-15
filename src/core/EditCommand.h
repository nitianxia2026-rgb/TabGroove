#pragma once

#include "core/Track.h"

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace tabgroove {

class EditCommand {
//所有可撤销编辑操作的基类，都要实现执行和撤销
public:
    virtual ~EditCommand() = default;
    virtual bool execute(SongModel& song) = 0;
    //返回true表示确实改了谱子，才需要压进撤销栈
    virtual void undo(SongModel& song) = 0;
};

//////////弦乐音符命令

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
    //备份这一小节这一整根弦，撤销时能把同弦截断的旧音符也还原回来
};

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

////////////鼓轨命令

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
    //备份当前槽位的所有鼓件，撤销时能还原开闭镲互斥前的状态
};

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

/////////曲目属性与结构命令

class SetBpmCommand final : public EditCommand {
public:
    explicit SetBpmCommand(int newBpm);
    bool execute(SongModel& song) override;
    void undo(SongModel& song) override;

private:
    int newBpm_;
    int oldBpm_ = 120;
};

class SetTitleCommand final : public EditCommand {
public:
    explicit SetTitleCommand(std::string newTitle);
    bool execute(SongModel& song) override;
    void undo(SongModel& song) override;

private:
    std::string newTitle_;
    std::string oldTitle_;
};

class SongStructureCommand final : public EditCommand {
//增删轨、增减小节、切拍号这些低频操作直接传lambda加整曲备份，省得写一堆类
public:
    explicit SongStructureCommand(std::function<void(SongModel&)> action);
    bool execute(SongModel& song) override;
    void undo(SongModel& song) override;

private:
    std::function<void(SongModel&)> action_;
    SongModel before_;
};

///////////////撤销重做历史双栈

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

}
