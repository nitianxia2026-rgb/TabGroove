#include "TabGrooveFacade.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <mutex>

namespace tabgroove {

namespace {

std::vector<int> defaultTuningForKind(InstrumentKind kind) {
    switch (kind) {
        case InstrumentKind::AcousticGuitar:
        case InstrumentKind::ElectricGuitar:
            // stringIdx 0..5 -> 1弦 e4 (64) 到 6弦 E2 (40)
            return {64, 59, 55, 50, 45, 40};
        case InstrumentKind::ElectricBass:
            // stringIdx 0..3 -> 1弦 G2 (43) 到 4弦 E1 (28)
            return {43, 38, 33, 28};
        case InstrumentKind::DrumKit:
            return {};
    }
    return {};
}

int stringCountForKind(InstrumentKind kind) {
    if (kind == InstrumentKind::AcousticGuitar || kind == InstrumentKind::ElectricGuitar) return 6;
    if (kind == InstrumentKind::ElectricBass) return 4;
    return 0;
}

StringMeasureData makeEmptyStringMeasure(int stringCount, int slotsPerBar) {
    StringMeasureData m;
    m.notes.assign(static_cast<size_t>(stringCount),
                   std::vector<StringNoteData>(static_cast<size_t>(slotsPerBar)));
    return m;
}

DrumMeasureData makeEmptyDrumMeasure(int slotsPerBar) {
    DrumMeasureData m;
    m.slotHits.assign(static_cast<size_t>(slotsPerBar), {});
    return m;
}

TrackSnapshot makeTrack(InstrumentKind kind, const std::string& name, int measureCount, int slotsPerBar) {
    TrackSnapshot t;
    t.name = name;
    t.kind = kind;
    t.stringCount = stringCountForKind(kind);
    t.tuningMidi = defaultTuningForKind(kind);
    t.volume = 0.8f;
    t.overdriveEnabled = (kind == InstrumentKind::ElectricGuitar);

    if (kind == InstrumentKind::DrumKit) {
        t.drumMeasures.assign(static_cast<size_t>(measureCount), makeEmptyDrumMeasure(slotsPerBar));
    } else {
        t.stringMeasures.assign(static_cast<size_t>(measureCount),
                                makeEmptyStringMeasure(t.stringCount, slotsPerBar));
    }
    return t;
}

void applyMonophonicStringNote(StringMeasureData& measure, int stringIdx, int slotIdx,
                               int fret, int durationSteps, Articulation tech) {
    auto& row = measure.notes[static_cast<size_t>(stringIdx)];
    const int slotsPerBar = static_cast<int>(row.size());
    const int clampedDur = std::max(1, std::min(durationSteps, slotsPerBar - slotIdx));

    // 1. 截断前面延伸越过 slotIdx 的同弦旧音符
    for (int p = 0; p < slotIdx; ++p) {
        if (row[static_cast<size_t>(p)].fret >= 0 &&
            p + row[static_cast<size_t>(p)].durationSteps > slotIdx) {
            row[static_cast<size_t>(p)].durationSteps = slotIdx - p;
        }
    }
    // 2. 清除被当前新音符时值区间覆盖的后续同弦旧音符
    for (int s = slotIdx + 1; s < slotIdx + clampedDur && s < slotsPerBar; ++s) {
        row[static_cast<size_t>(s)] = StringNoteData{};
    }

    StringNoteData note;
    note.fret = std::clamp(fret, 0, 24);
    note.durationSteps = clampedDur;
    note.articulation = tech;
    row[static_cast<size_t>(slotIdx)] = note;
}

void putDrumHit(DrumMeasureData& measure, int slotIdx, DrumPiece piece, VelocityLevel vel) {
    auto& hits = measure.slotHits[static_cast<size_t>(slotIdx)];
    // 同槽内闭镲与开镲自动互斥，同种鼓件覆盖更新力度
    hits.erase(std::remove_if(hits.begin(), hits.end(), [&](const DrumHitData& h) {
        if (h.piece == piece) return true;
        if (piece == DrumPiece::ClosedHiHat && h.piece == DrumPiece::OpenHiHat) return true;
        if (piece == DrumPiece::OpenHiHat && h.piece == DrumPiece::ClosedHiHat) return true;
        return false;
    }), hits.end());
    hits.push_back(DrumHitData{piece, vel});
}

std::filesystem::path toFsPath(const std::string& utf8Path) {
#if defined(__cpp_char8_t)
    return std::filesystem::path(std::u8string(utf8Path.begin(), utf8Path.end()));
#else
    return std::filesystem::u8path(utf8Path);
#endif
}

} // namespace

struct TabGrooveFacade::Impl {
    mutable std::mutex mutex;
    SongSnapshot workingSong;
    std::shared_ptr<const SongSnapshot> publishedSnapshot;

    std::vector<SongSnapshot> undoStack;
    std::vector<SongSnapshot> redoStack;
    std::function<void()> onSongChanged;

    // Day 1 实时时钟模拟播放头（后续由子系统 A 替换为 miniaudio 精确音频采样时钟）
    bool isPlaying = false;
    double pausedElapsedSlots = 0.0;
    std::chrono::steady_clock::time_point playStartTime;

    Impl() {
        resetToDefaultProject();
    }

    void publishLocked() {
        publishedSnapshot = std::make_shared<const SongSnapshot>(workingSong);
    }

    void notifyChanged() {
        if (onSongChanged) {
            onSongChanged();
        }
    }

    void pushUndoLocked() {
        undoStack.push_back(workingSong);
        if (undoStack.size() > 100) {
            undoStack.erase(undoStack.begin());
        }
        redoStack.clear();
    }

    void stopPlaybackLocked() {
        isPlaying = false;
        pausedElapsedSlots = 0.0;
    }

    void resetToDefaultProject() {
        std::lock_guard<std::mutex> lock(mutex);
        stopPlaybackLocked();
        undoStack.clear();
        redoStack.clear();

        SongSnapshot s;
        s.title = "New TabGroove Project";
        s.bpm = 120;
        s.beatsPerBar = 4;
        s.slotsPerBar = 16;
        s.measureCount = 4;
        s.metronomeEnabled = false;
        s.tracks.push_back(makeTrack(InstrumentKind::ElectricGuitar, "1. 过载电吉他", 4, 16));
        s.tracks.push_back(makeTrack(InstrumentKind::DrumKit, "2. 标准爵士鼓", 4, 16));

        workingSong = std::move(s);
        publishLocked();
    }

    void populateDemoLocked(int demoIndex) {
        stopPlaybackLocked();
        undoStack.clear();
        redoStack.clear();

        SongSnapshot s;
        s.beatsPerBar = 4;
        s.slotsPerBar = 16;
        s.measureCount = 4;
        s.metronomeEnabled = false;

        if (demoIndex == 0) {
            s.title = "Demo 1 - Power Chord Rock Riff";
            s.bpm = 120;
            auto gtr = makeTrack(InstrumentKind::ElectricGuitar, "Overdrive Guitar", 4, 16);
            auto bass = makeTrack(InstrumentKind::ElectricBass, "Rock Bass", 4, 16);
            auto drums = makeTrack(InstrumentKind::DrumKit, "Studio Drum Kit", 4, 16);

            const int roots[4] = {0, 3, 5, 3}; // E5 -> G5 -> A5 -> G5
            for (int m = 0; m < 4; ++m) {
                const int r = roots[m];
                for (int beat = 0; beat < 4; ++beat) {
                    const int slot = beat * 4;
                    Articulation art = (beat % 2 == 1) ? Articulation::PalmMute : Articulation::Normal;
                    applyMonophonicStringNote(gtr.stringMeasures[static_cast<size_t>(m)], 5, slot, r, 4, art);
                    applyMonophonicStringNote(gtr.stringMeasures[static_cast<size_t>(m)], 4, slot, r + 2, 4, art);
                    applyMonophonicStringNote(bass.stringMeasures[static_cast<size_t>(m)], 3, slot, r, 4, Articulation::Normal);
                }
                for (int slot = 0; slot < 16; slot += 2) {
                    putDrumHit(drums.drumMeasures[static_cast<size_t>(m)], slot,
                               (slot == 14) ? DrumPiece::OpenHiHat : DrumPiece::ClosedHiHat,
                               (slot % 4 == 0) ? VelocityLevel::Accent : VelocityLevel::Normal);
                }
                if (m == 0) {
                    putDrumHit(drums.drumMeasures[0], 0, DrumPiece::Crash, VelocityLevel::Accent);
                }
                putDrumHit(drums.drumMeasures[static_cast<size_t>(m)], 0, DrumPiece::Kick, VelocityLevel::Accent);
                putDrumHit(drums.drumMeasures[static_cast<size_t>(m)], 8, DrumPiece::Kick, VelocityLevel::Normal);
                putDrumHit(drums.drumMeasures[static_cast<size_t>(m)], 10, DrumPiece::Kick, VelocityLevel::Normal);
                putDrumHit(drums.drumMeasures[static_cast<size_t>(m)], 4, DrumPiece::Snare, VelocityLevel::Accent);
                putDrumHit(drums.drumMeasures[static_cast<size_t>(m)], 12, DrumPiece::Snare, VelocityLevel::Accent);
            }
            s.tracks = {std::move(gtr), std::move(bass), std::move(drums)};
        } else {
            s.title = "Demo 2 - Acoustic Arpeggio & Jazz-Funk Groove";
            s.bpm = 96;
            auto gtr = makeTrack(InstrumentKind::AcousticGuitar, "Acoustic Guitar", 4, 16);
            gtr.delayEnabled = true;
            auto drums = makeTrack(InstrumentKind::DrumKit, "Jazz-Funk Drums", 4, 16);

            for (int m = 0; m < 4; ++m) {
                // Am7 -> Cmaj7 arpeggio with LetRing
                const int bassFret = (m % 2 == 0) ? 0 : 3;
                applyMonophonicStringNote(gtr.stringMeasures[static_cast<size_t>(m)], 4, 0, bassFret, 4, Articulation::LetRing);
                applyMonophonicStringNote(gtr.stringMeasures[static_cast<size_t>(m)], 3, 2, 2, 4, Articulation::LetRing);
                applyMonophonicStringNote(gtr.stringMeasures[static_cast<size_t>(m)], 2, 4, 0, 4, Articulation::LetRing);
                applyMonophonicStringNote(gtr.stringMeasures[static_cast<size_t>(m)], 1, 6, 1, 4, Articulation::LetRing);
                applyMonophonicStringNote(gtr.stringMeasures[static_cast<size_t>(m)], 0, 8, 0, 4, Articulation::LetRing);
                applyMonophonicStringNote(gtr.stringMeasures[static_cast<size_t>(m)], 1, 12, 3, 4, Articulation::Slide);

                for (int slot = 0; slot < 16; slot += 2) {
                    putDrumHit(drums.drumMeasures[static_cast<size_t>(m)], slot, DrumPiece::Ride, VelocityLevel::Normal);
                }
                putDrumHit(drums.drumMeasures[static_cast<size_t>(m)], 0, DrumPiece::Kick, VelocityLevel::Accent);
                putDrumHit(drums.drumMeasures[static_cast<size_t>(m)], 6, DrumPiece::Kick, VelocityLevel::Normal);
                putDrumHit(drums.drumMeasures[static_cast<size_t>(m)], 4, DrumPiece::Snare, VelocityLevel::Accent);
                putDrumHit(drums.drumMeasures[static_cast<size_t>(m)], 7, DrumPiece::Snare, VelocityLevel::Ghost);
                putDrumHit(drums.drumMeasures[static_cast<size_t>(m)], 9, DrumPiece::Snare, VelocityLevel::Ghost);
                putDrumHit(drums.drumMeasures[static_cast<size_t>(m)], 12, DrumPiece::Snare, VelocityLevel::Accent);
            }
            s.tracks = {std::move(gtr), std::move(drums)};
        }

        workingSong = std::move(s);
        publishLocked();
    }
};

TabGrooveFacade::TabGrooveFacade() : impl_(std::make_unique<Impl>()) {
    // 默认启动直接加载 Demo 0 以便 UI 第一时间看到丰富谱面效果
    impl_->populateDemoLocked(0);
}

TabGrooveFacade::~TabGrooveFacade() = default;

std::shared_ptr<const SongSnapshot> TabGrooveFacade::getSnapshot() const {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    return impl_->publishedSnapshot;
}

bool TabGrooveFacade::canUndo() const {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    return !impl_->undoStack.empty();
}

bool TabGrooveFacade::canRedo() const {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    return !impl_->redoStack.empty();
}

void TabGrooveFacade::setTitle(const std::string& utf8Title) {
    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        if (impl_->workingSong.title == utf8Title) return;
        impl_->pushUndoLocked();
        impl_->workingSong.title = utf8Title;
        impl_->publishLocked();
    }
    impl_->notifyChanged();
}

void TabGrooveFacade::setBpm(int bpm) {
    const int clamped = std::clamp(bpm, 40, 240);
    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        if (impl_->workingSong.bpm == clamped) return;
        if (impl_->isPlaying) {
            const auto now = std::chrono::steady_clock::now();
            const double sec = std::chrono::duration<double>(now - impl_->playStartTime).count();
            const double oldSlotSec = 15.0 / static_cast<double>(impl_->workingSong.bpm);
            impl_->pausedElapsedSlots += sec / oldSlotSec;
            impl_->playStartTime = now;
        }
        impl_->pushUndoLocked();
        impl_->workingSong.bpm = clamped;
        impl_->publishLocked();
    }
    impl_->notifyChanged();
}

void TabGrooveFacade::setTimeSignature(int beatsPerBar) {
    if (beatsPerBar != 3 && beatsPerBar != 4) return;
    const int newSlots = beatsPerBar * 4;
    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        if (impl_->workingSong.beatsPerBar == beatsPerBar) return;
        impl_->pushUndoLocked();
        impl_->workingSong.beatsPerBar = beatsPerBar;
        impl_->workingSong.slotsPerBar = newSlots;

        for (auto& t : impl_->workingSong.tracks) {
            if (t.kind == InstrumentKind::DrumKit) {
                for (auto& m : t.drumMeasures) {
                    m.slotHits.resize(static_cast<size_t>(newSlots));
                }
            } else {
                for (auto& m : t.stringMeasures) {
                    for (auto& sRow : m.notes) {
                        sRow.resize(static_cast<size_t>(newSlots));
                        for (int s = 0; s < newSlots; ++s) {
                            if (sRow[static_cast<size_t>(s)].fret >= 0) {
                                sRow[static_cast<size_t>(s)].durationSteps =
                                    std::min(sRow[static_cast<size_t>(s)].durationSteps, newSlots - s);
                            }
                        }
                    }
                }
            }
        }
        impl_->publishLocked();
    }
    impl_->notifyChanged();
}

int TabGrooveFacade::addTrack(InstrumentKind kind, const std::string& utf8Name) {
    int newIdx = 0;
    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        impl_->pushUndoLocked();
        impl_->workingSong.tracks.push_back(
            makeTrack(kind, utf8Name.empty() ? "New Track" : utf8Name,
                      impl_->workingSong.measureCount, impl_->workingSong.slotsPerBar));
        newIdx = static_cast<int>(impl_->workingSong.tracks.size()) - 1;
        impl_->publishLocked();
    }
    impl_->notifyChanged();
    return newIdx;
}

void TabGrooveFacade::removeTrack(int trackIdx) {
    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        if (impl_->workingSong.tracks.size() <= 1) return;
        if (trackIdx < 0 || trackIdx >= static_cast<int>(impl_->workingSong.tracks.size())) return;
        impl_->pushUndoLocked();
        impl_->workingSong.tracks.erase(impl_->workingSong.tracks.begin() + trackIdx);
        impl_->publishLocked();
    }
    impl_->notifyChanged();
}

void TabGrooveFacade::addMeasure() {
    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        impl_->pushUndoLocked();
        impl_->workingSong.measureCount += 1;
        const int slots = impl_->workingSong.slotsPerBar;
        for (auto& t : impl_->workingSong.tracks) {
            if (t.kind == InstrumentKind::DrumKit) {
                t.drumMeasures.push_back(makeEmptyDrumMeasure(slots));
            } else {
                t.stringMeasures.push_back(makeEmptyStringMeasure(t.stringCount, slots));
            }
        }
        impl_->publishLocked();
    }
    impl_->notifyChanged();
}

void TabGrooveFacade::removeLastMeasure() {
    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        if (impl_->workingSong.measureCount <= 1) return;
        impl_->pushUndoLocked();
        impl_->workingSong.measureCount -= 1;
        for (auto& t : impl_->workingSong.tracks) {
            if (t.kind == InstrumentKind::DrumKit && !t.drumMeasures.empty()) {
                t.drumMeasures.pop_back();
            } else if (!t.stringMeasures.empty()) {
                t.stringMeasures.pop_back();
            }
        }
        impl_->publishLocked();
    }
    impl_->notifyChanged();
}

void TabGrooveFacade::setStringNote(int trackIdx, int measureIdx, int slotIdx, int stringIdx,
                                    int fret, int durationSteps, Articulation tech) {
    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        auto& s = impl_->workingSong;
        if (trackIdx < 0 || trackIdx >= static_cast<int>(s.tracks.size())) return;
        auto& t = s.tracks[static_cast<size_t>(trackIdx)];
        if (t.kind == InstrumentKind::DrumKit) return;
        if (measureIdx < 0 || measureIdx >= s.measureCount) return;
        if (slotIdx < 0 || slotIdx >= s.slotsPerBar) return;
        if (stringIdx < 0 || stringIdx >= t.stringCount) return;
        if (fret < 0 || fret > 24) return;

        impl_->pushUndoLocked();
        applyMonophonicStringNote(t.stringMeasures[static_cast<size_t>(measureIdx)],
                                  stringIdx, slotIdx, fret, durationSteps, tech);
        impl_->publishLocked();
    }
    impl_->notifyChanged();
}

void TabGrooveFacade::clearStringNote(int trackIdx, int measureIdx, int slotIdx, int stringIdx) {
    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        auto& s = impl_->workingSong;
        if (trackIdx < 0 || trackIdx >= static_cast<int>(s.tracks.size())) return;
        auto& t = s.tracks[static_cast<size_t>(trackIdx)];
        if (t.kind == InstrumentKind::DrumKit) return;
        if (measureIdx < 0 || measureIdx >= s.measureCount) return;
        if (slotIdx < 0 || slotIdx >= s.slotsPerBar) return;
        if (stringIdx < 0 || stringIdx >= t.stringCount) return;

        auto& cell = t.stringMeasures[static_cast<size_t>(measureIdx)]
                         .notes[static_cast<size_t>(stringIdx)][static_cast<size_t>(slotIdx)];
        if (cell.fret < 0) return;

        impl_->pushUndoLocked();
        cell = StringNoteData{};
        impl_->publishLocked();
    }
    impl_->notifyChanged();
}

void TabGrooveFacade::setDrumHit(int trackIdx, int measureIdx, int slotIdx,
                                 DrumPiece piece, VelocityLevel vel) {
    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        auto& s = impl_->workingSong;
        if (trackIdx < 0 || trackIdx >= static_cast<int>(s.tracks.size())) return;
        auto& t = s.tracks[static_cast<size_t>(trackIdx)];
        if (t.kind != InstrumentKind::DrumKit) return;
        if (measureIdx < 0 || measureIdx >= s.measureCount) return;
        if (slotIdx < 0 || slotIdx >= s.slotsPerBar) return;

        impl_->pushUndoLocked();
        putDrumHit(t.drumMeasures[static_cast<size_t>(measureIdx)], slotIdx, piece, vel);
        impl_->publishLocked();
    }
    impl_->notifyChanged();
}

void TabGrooveFacade::clearDrumHit(int trackIdx, int measureIdx, int slotIdx, DrumPiece piece) {
    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        auto& s = impl_->workingSong;
        if (trackIdx < 0 || trackIdx >= static_cast<int>(s.tracks.size())) return;
        auto& t = s.tracks[static_cast<size_t>(trackIdx)];
        if (t.kind != InstrumentKind::DrumKit) return;
        if (measureIdx < 0 || measureIdx >= s.measureCount) return;
        if (slotIdx < 0 || slotIdx >= s.slotsPerBar) return;

        auto& hits = t.drumMeasures[static_cast<size_t>(measureIdx)].slotHits[static_cast<size_t>(slotIdx)];
        const auto oldSize = hits.size();
        impl_->pushUndoLocked();
        hits.erase(std::remove_if(hits.begin(), hits.end(),
                                  [&](const DrumHitData& h) { return h.piece == piece; }),
                   hits.end());
        if (hits.size() == oldSize) {
            impl_->undoStack.pop_back();
            return;
        }
        impl_->publishLocked();
    }
    impl_->notifyChanged();
}

void TabGrooveFacade::clearDrumMeasure(int trackIdx, int measureIdx) {
    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        auto& s = impl_->workingSong;
        if (trackIdx < 0 || trackIdx >= static_cast<int>(s.tracks.size())) return;
        auto& t = s.tracks[static_cast<size_t>(trackIdx)];
        if (t.kind != InstrumentKind::DrumKit) return;
        if (measureIdx < 0 || measureIdx >= s.measureCount) return;

        impl_->pushUndoLocked();
        t.drumMeasures[static_cast<size_t>(measureIdx)] = makeEmptyDrumMeasure(s.slotsPerBar);
        impl_->publishLocked();
    }
    impl_->notifyChanged();
}

void TabGrooveFacade::setTrackVolume(int trackIdx, float volume0To1) {
    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        if (trackIdx < 0 || trackIdx >= static_cast<int>(impl_->workingSong.tracks.size())) return;
        impl_->workingSong.tracks[static_cast<size_t>(trackIdx)].volume = std::clamp(volume0To1, 0.0f, 1.0f);
        impl_->publishLocked();
    }
    impl_->notifyChanged();
}

void TabGrooveFacade::setTrackMute(int trackIdx, bool muted) {
    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        if (trackIdx < 0 || trackIdx >= static_cast<int>(impl_->workingSong.tracks.size())) return;
        impl_->workingSong.tracks[static_cast<size_t>(trackIdx)].muted = muted;
        impl_->publishLocked();
    }
    impl_->notifyChanged();
}

void TabGrooveFacade::setTrackSolo(int trackIdx, bool soloed) {
    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        if (trackIdx < 0 || trackIdx >= static_cast<int>(impl_->workingSong.tracks.size())) return;
        impl_->workingSong.tracks[static_cast<size_t>(trackIdx)].soloed = soloed;
        impl_->publishLocked();
    }
    impl_->notifyChanged();
}

void TabGrooveFacade::setTrackEffect(int trackIdx, EffectKind effect, bool enabled) {
    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        if (trackIdx < 0 || trackIdx >= static_cast<int>(impl_->workingSong.tracks.size())) return;
        auto& t = impl_->workingSong.tracks[static_cast<size_t>(trackIdx)];
        switch (effect) {
            case EffectKind::Overdrive: t.overdriveEnabled = enabled; break;
            case EffectKind::Delay:     t.delayEnabled = enabled; break;
            case EffectKind::LowPass:   t.lowPassEnabled = enabled; break;
        }
        impl_->publishLocked();
    }
    impl_->notifyChanged();
}

void TabGrooveFacade::undo() {
    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        if (impl_->undoStack.empty()) return;
        impl_->redoStack.push_back(impl_->workingSong);
        impl_->workingSong = std::move(impl_->undoStack.back());
        impl_->undoStack.pop_back();
        impl_->publishLocked();
    }
    impl_->notifyChanged();
}

void TabGrooveFacade::redo() {
    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        if (impl_->redoStack.empty()) return;
        impl_->undoStack.push_back(impl_->workingSong);
        impl_->workingSong = std::move(impl_->redoStack.back());
        impl_->redoStack.pop_back();
        impl_->publishLocked();
    }
    impl_->notifyChanged();
}

void TabGrooveFacade::play() {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    if (impl_->isPlaying) return;
    const double totalSlots =
        static_cast<double>(impl_->workingSong.measureCount * impl_->workingSong.slotsPerBar);
    if (impl_->pausedElapsedSlots >= totalSlots) {
        impl_->pausedElapsedSlots = 0.0;
    }
    impl_->playStartTime = std::chrono::steady_clock::now();
    impl_->isPlaying = true;
}

void TabGrooveFacade::pause() {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    if (!impl_->isPlaying) return;
    const auto now = std::chrono::steady_clock::now();
    const double sec = std::chrono::duration<double>(now - impl_->playStartTime).count();
    const double slotSec = 15.0 / static_cast<double>(impl_->workingSong.bpm);
    impl_->pausedElapsedSlots += sec / slotSec;
    impl_->isPlaying = false;
}

void TabGrooveFacade::stop() {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    impl_->stopPlaybackLocked();
}

void TabGrooveFacade::seek(int measureIdx, int slotIdx) {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    const int m = std::clamp(measureIdx, 0, std::max(0, impl_->workingSong.measureCount - 1));
    const int s = std::clamp(slotIdx, 0, std::max(0, impl_->workingSong.slotsPerBar - 1));
    impl_->pausedElapsedSlots = static_cast<double>(m * impl_->workingSong.slotsPerBar + s);
    if (impl_->isPlaying) {
        impl_->playStartTime = std::chrono::steady_clock::now();
    }
}

void TabGrooveFacade::setMetronomeEnabled(bool enabled) {
    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        impl_->workingSong.metronomeEnabled = enabled;
        impl_->publishLocked();
    }
    impl_->notifyChanged();
}

PlayheadState TabGrooveFacade::getPlayhead() const {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    PlayheadState st;
    const int slotsPerBar = std::max(1, impl_->workingSong.slotsPerBar);
    const double totalSlots = static_cast<double>(impl_->workingSong.measureCount * slotsPerBar);

    double elapsed = impl_->pausedElapsedSlots;
    if (impl_->isPlaying) {
        const auto now = std::chrono::steady_clock::now();
        const double sec = std::chrono::duration<double>(now - impl_->playStartTime).count();
        const double slotSec = 15.0 / static_cast<double>(impl_->workingSong.bpm);
        elapsed += sec / slotSec;
        if (elapsed >= totalSlots) {
            // 播完最后一小节自动停止归零
            impl_->isPlaying = false;
            impl_->pausedElapsedSlots = 0.0;
            elapsed = 0.0;
        }
    }

    st.isPlaying = impl_->isPlaying;
    const int wholeSlot = std::clamp(static_cast<int>(std::floor(elapsed)),
                                     0, std::max(0, static_cast<int>(totalSlots) - 1));
    st.currentMeasure = wholeSlot / slotsPerBar;
    st.currentSlot = wholeSlot % slotsPerBar;
    st.slotProgress = static_cast<float>(elapsed - std::floor(elapsed));
    return st;
}

void TabGrooveFacade::previewStringNote(int /*trackIdx*/, int /*stringIdx*/,
                                        int /*fret*/, Articulation /*tech*/) {
    // Day 1 Stub: 音频引擎接入后触发实时 Karplus-Strong 单音试听
}

void TabGrooveFacade::previewDrumHit(DrumPiece /*piece*/, VelocityLevel /*vel*/) {
    // Day 1 Stub: 音频引擎接入后触发真鼓 WAV 采样单音试听
}

void TabGrooveFacade::newProject() {
    impl_->resetToDefaultProject();
    impl_->notifyChanged();
}

Result TabGrooveFacade::loadDemo(int demoIndex) {
    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        impl_->populateDemoLocked((demoIndex == 1) ? 1 : 0);
    }
    impl_->notifyChanged();
    return {true, ""};
}

Result TabGrooveFacade::loadProjectJson(const std::string& utf8Path) {
    std::ifstream in(toFsPath(utf8Path), std::ios::binary);
    if (!in.is_open()) {
        return {false, "无法打开工程文件，请检查路径是否存在：" + utf8Path};
    }
    // Day 1 Stub: 验证 UTF-8/中文路径文件可读性并加载预设快照；完整 JSON 反序列化在 src/io 中实现
    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        impl_->populateDemoLocked(0);
        impl_->workingSong.title = toFsPath(utf8Path).stem().u8string();
        impl_->publishLocked();
    }
    impl_->notifyChanged();
    return {true, ""};
}

Result TabGrooveFacade::saveProjectJson(const std::string& utf8Path) {
    std::ofstream out(toFsPath(utf8Path), std::ios::binary);
    if (!out.is_open()) {
        return {false, "无法写入工程文件：" + utf8Path};
    }
    auto snap = getSnapshot();
    out << "{\n"
        << "  \"title\": \"" << snap->title << "\",\n"
        << "  \"bpm\": " << snap->bpm << ",\n"
        << "  \"beatsPerBar\": " << snap->beatsPerBar << ",\n"
        << "  \"measureCount\": " << snap->measureCount << ",\n"
        << "  \"trackCount\": " << snap->tracks.size() << "\n"
        << "}\n";
    return {true, ""};
}

Result TabGrooveFacade::exportWav(const std::string& utf8Path) {
    std::ofstream out(toFsPath(utf8Path), std::ios::binary);
    if (!out.is_open()) {
        return {false, "无法导出 WAV 文件：" + utf8Path};
    }
    // Day 1 Stub: 写入合法的 44 字节立体声 44.1kHz 16-bit WAV 头 + 0.5 秒静音帧供 UI 联调验证
    const uint32_t sampleRate = 44100;
    const uint16_t channels = 2;
    const uint16_t bitsPerSample = 16;
    const uint32_t numFrames = sampleRate / 2;
    const uint32_t dataBytes = numFrames * channels * (bitsPerSample / 8);
    const uint32_t riffSize = 36 + dataBytes;
    const uint32_t byteRate = sampleRate * channels * (bitsPerSample / 8);
    const uint16_t blockAlign = channels * (bitsPerSample / 8);

    auto writeU32 = [&](uint32_t v) { out.write(reinterpret_cast<const char*>(&v), 4); };
    auto writeU16 = [&](uint16_t v) { out.write(reinterpret_cast<const char*>(&v), 2); };

    out.write("RIFF", 4);
    writeU32(riffSize);
    out.write("WAVEfmt ", 8);
    writeU32(16);
    writeU16(1);
    writeU16(channels);
    writeU32(sampleRate);
    writeU32(byteRate);
    writeU16(blockAlign);
    writeU16(bitsPerSample);
    out.write("data", 4);
    writeU32(dataBytes);
    std::vector<char> silence(dataBytes, 0);
    out.write(silence.data(), static_cast<std::streamsize>(silence.size()));
    return {true, ""};
}

Result TabGrooveFacade::exportMidi(const std::string& utf8Path) {
    std::ofstream out(toFsPath(utf8Path), std::ios::binary);
    if (!out.is_open()) {
        return {false, "无法导出 MIDI 文件：" + utf8Path};
    }
    // Day 1 Stub: 写入最小合法 SMF Format 1 (PPQ=480) 文件头与结束轨，后续由 src/io/MidiExporter 替换
    const unsigned char minimalSmf[] = {
        'M', 'T', 'h', 'd', 0x00, 0x00, 0x00, 0x06,
        0x00, 0x01, // Format 1
        0x00, 0x01, // 1 track
        0x01, 0xE0, // PPQ = 480
        'M', 'T', 'r', 'k', 0x00, 0x00, 0x00, 0x04,
        0x00, 0xFF, 0x2F, 0x00
    };
    out.write(reinterpret_cast<const char*>(minimalSmf), sizeof(minimalSmf));
    return {true, ""};
}

void TabGrooveFacade::setOnSongChanged(std::function<void()> callback) {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    impl_->onSongChanged = std::move(callback);
}

} // namespace tabgroove
