#include "core/EditCommand.h"

#include <algorithm>

namespace tabgroove {

namespace {

StringTrack* findStringTrack(SongModel& song, int trackIdx) {
    if (trackIdx < 0 || trackIdx >= static_cast<int>(song.tracks.size())) return nullptr;
    return dynamic_cast<StringTrack*>(song.tracks[static_cast<size_t>(trackIdx)].get());
}

DrumTrack* findDrumTrack(SongModel& song, int trackIdx) {
    if (trackIdx < 0 || trackIdx >= static_cast<int>(song.tracks.size())) return nullptr;
    return dynamic_cast<DrumTrack*>(song.tracks[static_cast<size_t>(trackIdx)].get());
}

} // namespace

/////////////设置弦音符命令

SetStringNoteCommand::SetStringNoteCommand(int trackIdx, int measureIdx, int slotIdx, int stringIdx,
                                           int fret, int durationSteps, Articulation tech)
    : trackIdx_(trackIdx),
      measureIdx_(measureIdx),
      slotIdx_(slotIdx),
      stringIdx_(stringIdx),
      fret_(fret),
      durationSteps_(durationSteps),
      tech_(tech) {}

bool SetStringNoteCommand::execute(SongModel& song) {
    auto* track = findStringTrack(song, trackIdx_);
    if (!track) return false;
    beforeRow_ = track->stringRow(measureIdx_, stringIdx_);
    return track->setNote(measureIdx_, slotIdx_, stringIdx_, fret_, durationSteps_, tech_);
}

void SetStringNoteCommand::undo(SongModel& song) {
    if (auto* track = findStringTrack(song, trackIdx_)) {
        track->restoreStringRow(measureIdx_, stringIdx_, beforeRow_);
    }
}

//////////////清楚弦音符命令

ClearStringNoteCommand::ClearStringNoteCommand(int trackIdx, int measureIdx, int slotIdx, int stringIdx)
    : trackIdx_(trackIdx), measureIdx_(measureIdx), slotIdx_(slotIdx), stringIdx_(stringIdx) {}

bool ClearStringNoteCommand::execute(SongModel& song) {
    auto* track = findStringTrack(song, trackIdx_);
    if (!track) return false;
    beforeNote_ = track->noteAt(measureIdx_, slotIdx_, stringIdx_);
    return track->clearNote(measureIdx_, slotIdx_, stringIdx_);
}

void ClearStringNoteCommand::undo(SongModel& song) {
    if (auto* track = findStringTrack(song, trackIdx_)) {
        if (beforeNote_.fret >= 0) {
            track->setNote(measureIdx_, slotIdx_, stringIdx_,
                           beforeNote_.fret, beforeNote_.durationSteps, beforeNote_.articulation);
        }
    }
}

////////////设置鼓器件命令

SetDrumHitCommand::SetDrumHitCommand(int trackIdx, int measureIdx, int slotIdx,
                                     DrumPiece piece, VelocityLevel vel)
    : trackIdx_(trackIdx), measureIdx_(measureIdx), slotIdx_(slotIdx), piece_(piece), vel_(vel) {}

bool SetDrumHitCommand::execute(SongModel& song) {
    auto* track = findDrumTrack(song, trackIdx_);
    if (!track) return false;
    beforeHits_ = track->hitsAt(measureIdx_, slotIdx_);
    return track->setHit(measureIdx_, slotIdx_, piece_, vel_);
}

void SetDrumHitCommand::undo(SongModel& song) {
    if (auto* track = findDrumTrack(song, trackIdx_)) {
        track->restoreSlotHits(measureIdx_, slotIdx_, beforeHits_);
    }
}

//////////////清除鼓器件命令

ClearDrumHitCommand::ClearDrumHitCommand(int trackIdx, int measureIdx, int slotIdx, DrumPiece piece)
    : trackIdx_(trackIdx), measureIdx_(measureIdx), slotIdx_(slotIdx), piece_(piece) {}

bool ClearDrumHitCommand::execute(SongModel& song) {
    auto* track = findDrumTrack(song, trackIdx_);
    if (!track) return false;
    beforeHits_ = track->hitsAt(measureIdx_, slotIdx_);
    return track->clearHit(measureIdx_, slotIdx_, piece_);
}

void ClearDrumHitCommand::undo(SongModel& song) {
    if (auto* track = findDrumTrack(song, trackIdx_)) {
        track->restoreSlotHits(measureIdx_, slotIdx_, beforeHits_);
    }
}

///////////清除鼓小节命令

ClearDrumMeasureCommand::ClearDrumMeasureCommand(int trackIdx, int measureIdx)
    : trackIdx_(trackIdx), measureIdx_(measureIdx) {}

bool ClearDrumMeasureCommand::execute(SongModel& song) {
    auto* track = findDrumTrack(song, trackIdx_);
    if (!track) return false;
    beforeMeasure_ = track->measureAt(measureIdx_);
    return track->clearMeasure(measureIdx_, song.slotsPerBar);
}

void ClearDrumMeasureCommand::undo(SongModel& song) {
    if (auto* track = findDrumTrack(song, trackIdx_)) {
        track->restoreMeasure(measureIdx_, beforeMeasure_);
    }
}

//////////////Bpm和标题命令

SetBpmCommand::SetBpmCommand(int newBpm) : newBpm_(std::clamp(newBpm, 40, 240)) {}

bool SetBpmCommand::execute(SongModel& song) {
    if (song.bpm == newBpm_) return false;
    oldBpm_ = song.bpm;
    song.bpm = newBpm_;
    return true;
}

void SetBpmCommand::undo(SongModel& song) {
    song.bpm = oldBpm_;
}

SetTitleCommand::SetTitleCommand(std::string newTitle) : newTitle_(std::move(newTitle)) {}

bool SetTitleCommand::execute(SongModel& song) {
    if (song.title == newTitle_) return false;
    oldTitle_ = song.title;
    song.title = newTitle_;
    return true;
}

void SetTitleCommand::undo(SongModel& song) {
    song.title = oldTitle_;
}

////////////Song结构命令

SongStructureCommand::SongStructureCommand(std::function<void(SongModel&)> action)
    : action_(std::move(action)) {}

bool SongStructureCommand::execute(SongModel& song) {
    if (!action_) return false;
    before_ = song.clone();
    action_(song);
    return true;
}

void SongStructureCommand::undo(SongModel& song) {
    song = before_.clone();
}

//////////////////Command History
CommandHistory::CommandHistory(size_t maxDepth) : maxDepth_(std::max<size_t>(1, maxDepth)) {}

bool CommandHistory::execute(std::unique_ptr<EditCommand> cmd, SongModel& song) {
    if (!cmd || !cmd->execute(song)) {
        return false;
    }
    undoStack_.push_back(std::move(cmd));
    if (undoStack_.size() > maxDepth_) {
        undoStack_.erase(undoStack_.begin());
    }
    redoStack_.clear();
    return true;
}

bool CommandHistory::undo(SongModel& song) {
    if (undoStack_.empty()) return false;
    auto cmd = std::move(undoStack_.back());
    undoStack_.pop_back();
    cmd->undo(song);
    redoStack_.push_back(std::move(cmd));
    return true;
}

bool CommandHistory::redo(SongModel& song) {
    if (redoStack_.empty()) return false;
    auto cmd = std::move(redoStack_.back());
    redoStack_.pop_back();
    cmd->execute(song);
    undoStack_.push_back(std::move(cmd));
    return true;
}

void CommandHistory::clear() {
    undoStack_.clear();
    redoStack_.clear();
}

} // namespace tabgroove
