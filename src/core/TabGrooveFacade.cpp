#include "TabGrooveFacade.h"
#include "audio/AudioEngine.h"
#include "core/EditCommand.h"
#include "core/Track.h"
#include "io/FileExporter.h"
#include "io/ProjectSerializer.h"

#include <algorithm>
#include <mutex>

namespace tabgroove {

struct TabGrooveFacade::Impl {
    mutable std::mutex mutex;

    SongModel workingSong;
    std::shared_ptr<const SongSnapshot> publishedSnapshot;

    CommandHistory history;
    std::function<void()> onSongChanged;

    AudioEngine audioEngine{44100};
    //实时音频引擎，管播音、节拍器、单音试听和播放头

    Impl() {
        resetToDefaultProjectLocked();
    }

    std::shared_ptr<const SongSnapshot> publishLocked() {
        publishedSnapshot = std::make_shared<const SongSnapshot>(workingSong.buildSnapshot());
        return publishedSnapshot;
        //每次改完谱子都重新打一份只读快照发出去，ui和音频线程读的时候不用加锁
    }

    void syncAudioAndNotify(const std::shared_ptr<const SongSnapshot>& snap) {
        if (snap) {
            audioEngine.updateSnapshot(snap);
        }
        std::function<void()> cb;
        {
            std::lock_guard<std::mutex> lock(mutex);
            cb = onSongChanged;
        }
        if (cb) {
            cb();
        }
        //在锁外同步给音频引擎并通知ui重绘，防止回调里再调门面死锁
    }

    std::shared_ptr<const SongSnapshot> executeCommandLocked(std::unique_ptr<EditCommand> cmd) {
        if (!history.execute(std::move(cmd), workingSong)) {
            return nullptr;
        }
        return publishLocked();
    }

    Track* trackAtLocked(int trackIdx) {
        if (trackIdx < 0 || trackIdx >= static_cast<int>(workingSong.tracks.size())) {
            return nullptr;
        }
        return workingSong.tracks[static_cast<size_t>(trackIdx)].get();
    }

    std::shared_ptr<const SongSnapshot> resetToDefaultProjectLocked() {
        history.clear();

        SongModel s;
        s.title = "New TabGroove Project";
        s.bpm = 120;
        s.beatsPerBar = 4;
        s.slotsPerBar = 16;
        s.measureCount = 4;
        s.metronomeEnabled = false;
        s.tracks.push_back(createTrack(InstrumentKind::ElectricGuitar, "1. 过载电吉他", 4, 16));
        s.tracks.push_back(createTrack(InstrumentKind::DrumKit, "2. 标准爵士鼓", 4, 16));

        workingSong = std::move(s);
        return publishLocked();
    }

    std::shared_ptr<const SongSnapshot> populateDemoLocked(int demoIndex) {
        history.clear();

        SongModel s;
        s.beatsPerBar = 4;
        s.slotsPerBar = 16;
        s.measureCount = 4;
        s.metronomeEnabled = false;

        if (demoIndex == 0) {
            s.title = "Demo 1 - Power Chord Rock Riff";
            s.bpm = 120;
            auto gtr = std::make_unique<StringTrack>(InstrumentKind::ElectricGuitar, "Overdrive Guitar", 4, 16);
            auto bass = std::make_unique<StringTrack>(InstrumentKind::ElectricBass, "Rock Bass", 4, 16);
            auto drums = std::make_unique<DrumTrack>("Studio Drum Kit", 4, 16);

            const int roots[4] = {0, 3, 5, 3};
            //四个小节的强力和弦根音走向：E5 -> G5 -> A5 -> G5
            for (int m = 0; m < 4; ++m) {
                const int r = roots[m];
                for (int beat = 0; beat < 4; ++beat) {
                    const int slot = beat * 4;
                    Articulation art = (beat % 2 == 1) ? Articulation::PalmMute : Articulation::Normal;
                    gtr->setNote(m, slot, 5, r, 4, art);
                    gtr->setNote(m, slot, 4, r + 2, 4, art);
                    bass->setNote(m, slot, 3, r, 4, Articulation::Normal);
                }
                for (int slot = 0; slot < 16; slot += 2) {
                    drums->setHit(m, slot,
                                  (slot == 14) ? DrumPiece::OpenHiHat : DrumPiece::ClosedHiHat,
                                  (slot % 4 == 0) ? VelocityLevel::Accent : VelocityLevel::Normal);
                }
                if (m == 0) {
                    drums->setHit(0, 0, DrumPiece::Crash, VelocityLevel::Accent);
                }
                drums->setHit(m, 0, DrumPiece::Kick, VelocityLevel::Accent);
                drums->setHit(m, 8, DrumPiece::Kick, VelocityLevel::Normal);
                drums->setHit(m, 10, DrumPiece::Kick, VelocityLevel::Normal);
                drums->setHit(m, 4, DrumPiece::Snare, VelocityLevel::Accent);
                drums->setHit(m, 12, DrumPiece::Snare, VelocityLevel::Accent);
            }
            s.tracks.push_back(std::move(gtr));
            s.tracks.push_back(std::move(bass));
            s.tracks.push_back(std::move(drums));
        } else {
            s.title = "Demo 2 - Acoustic Arpeggio & Jazz-Funk Groove";
            s.bpm = 96;
            auto gtr = std::make_unique<StringTrack>(InstrumentKind::AcousticGuitar, "Acoustic Guitar", 4, 16);
            gtr->setEffectEnabled(EffectKind::Delay, true);
            auto drums = std::make_unique<DrumTrack>("Jazz-Funk Drums", 4, 16);

            for (int m = 0; m < 4; ++m) {
                const int bassFret = (m % 2 == 0) ? 0 : 3;
                //Am7到Cmaj7的分解和弦，配带延音和滑音
                gtr->setNote(m, 0, 4, bassFret, 4, Articulation::LetRing);
                gtr->setNote(m, 2, 3, 2, 4, Articulation::LetRing);
                gtr->setNote(m, 4, 2, 0, 4, Articulation::LetRing);
                gtr->setNote(m, 6, 1, 1, 4, Articulation::LetRing);
                gtr->setNote(m, 8, 0, 0, 4, Articulation::LetRing);
                gtr->setNote(m, 12, 1, 3, 4, Articulation::Slide);

                for (int slot = 0; slot < 16; slot += 2) {
                    drums->setHit(m, slot, DrumPiece::Ride, VelocityLevel::Normal);
                }
                drums->setHit(m, 0, DrumPiece::Kick, VelocityLevel::Accent);
                drums->setHit(m, 6, DrumPiece::Kick, VelocityLevel::Normal);
                drums->setHit(m, 4, DrumPiece::Snare, VelocityLevel::Accent);
                drums->setHit(m, 7, DrumPiece::Snare, VelocityLevel::Ghost);
                drums->setHit(m, 9, DrumPiece::Snare, VelocityLevel::Ghost);
                drums->setHit(m, 12, DrumPiece::Snare, VelocityLevel::Accent);
            }
            s.tracks.push_back(std::move(gtr));
            s.tracks.push_back(std::move(drums));
        }

        workingSong = std::move(s);
        return publishLocked();
    }
};

//////////门面构造与基础查询

TabGrooveFacade::TabGrooveFacade() : impl_(std::make_unique<Impl>()) {
    std::shared_ptr<const SongSnapshot> snap;
    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        snap = impl_->populateDemoLocked(0);
    }
    impl_->audioEngine.updateSnapshot(snap);
    //启动默认直接加载Demo 1，打开软件就能直接按播放试听
}

TabGrooveFacade::~TabGrooveFacade() = default;

std::shared_ptr<const SongSnapshot> TabGrooveFacade::getSnapshot() const {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    return impl_->publishedSnapshot;
}

bool TabGrooveFacade::canUndo() const {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    return impl_->history.canUndo();
}

bool TabGrooveFacade::canRedo() const {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    return impl_->history.canRedo();
}

/////////////曲谱结构与音符编辑

void TabGrooveFacade::setTitle(const std::string& utf8Title) {
    std::shared_ptr<const SongSnapshot> snap;
    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        snap = impl_->executeCommandLocked(std::make_unique<SetTitleCommand>(utf8Title));
    }
    if (snap) impl_->syncAudioAndNotify(snap);
}

void TabGrooveFacade::setBpm(int bpm) {
    const int clamped = std::clamp(bpm, 40, 240);
    std::shared_ptr<const SongSnapshot> snap;
    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        if (impl_->workingSong.bpm == clamped) return;
        snap = impl_->executeCommandLocked(std::make_unique<SetBpmCommand>(clamped));
    }
    if (snap) impl_->syncAudioAndNotify(snap);
}

void TabGrooveFacade::setTimeSignature(int beatsPerBar) {
    if (beatsPerBar != 3 && beatsPerBar != 4) return;
    const int newSlots = beatsPerBar * 4;
    std::shared_ptr<const SongSnapshot> snap;
    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        if (impl_->workingSong.beatsPerBar == beatsPerBar) return;
        snap = impl_->executeCommandLocked(std::make_unique<SongStructureCommand>(
            [beatsPerBar, newSlots](SongModel& song) {
                song.beatsPerBar = beatsPerBar;
                song.slotsPerBar = newSlots;
                for (auto& track : song.tracks) {
                    track->resizeSlotsPerBar(newSlots);
                }
            }));
    }
    if (snap) impl_->syncAudioAndNotify(snap);
}

int TabGrooveFacade::addTrack(InstrumentKind kind, const std::string& utf8Name) {
    int newIdx = 0;
    const std::string finalName = utf8Name.empty() ? "New Track" : utf8Name;
    std::shared_ptr<const SongSnapshot> snap;
    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        snap = impl_->executeCommandLocked(std::make_unique<SongStructureCommand>(
            [kind, finalName](SongModel& song) {
                song.tracks.push_back(createTrack(kind, finalName, song.measureCount, song.slotsPerBar));
            }));
        newIdx = static_cast<int>(impl_->workingSong.tracks.size()) - 1;
    }
    if (snap) impl_->syncAudioAndNotify(snap);
    return newIdx;
}

void TabGrooveFacade::removeTrack(int trackIdx) {
    std::shared_ptr<const SongSnapshot> snap;
    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        if (impl_->workingSong.tracks.size() <= 1) return;
        if (trackIdx < 0 || trackIdx >= static_cast<int>(impl_->workingSong.tracks.size())) return;
        snap = impl_->executeCommandLocked(std::make_unique<SongStructureCommand>(
            [trackIdx](SongModel& song) {
                if (song.tracks.size() > 1 &&
                    trackIdx >= 0 && trackIdx < static_cast<int>(song.tracks.size())) {
                    song.tracks.erase(song.tracks.begin() + trackIdx);
                }
            }));
    }
    if (snap) impl_->syncAudioAndNotify(snap);
}

void TabGrooveFacade::addMeasure() {
    std::shared_ptr<const SongSnapshot> snap;
    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        snap = impl_->executeCommandLocked(std::make_unique<SongStructureCommand>(
            [](SongModel& song) {
                song.measureCount += 1;
                for (auto& track : song.tracks) {
                    track->addMeasure(song.slotsPerBar);
                }
            }));
    }
    if (snap) impl_->syncAudioAndNotify(snap);
}

void TabGrooveFacade::removeLastMeasure() {
    std::shared_ptr<const SongSnapshot> snap;
    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        if (impl_->workingSong.measureCount <= 1) return;
        snap = impl_->executeCommandLocked(std::make_unique<SongStructureCommand>(
            [](SongModel& song) {
                if (song.measureCount > 1) {
                    song.measureCount -= 1;
                    for (auto& track : song.tracks) {
                        track->removeLastMeasure();
                    }
                }
            }));
    }
    if (snap) impl_->syncAudioAndNotify(snap);
}

void TabGrooveFacade::setStringNote(int trackIdx, int measureIdx, int slotIdx, int stringIdx,
                                    int fret, int durationSteps, Articulation tech) {
    std::shared_ptr<const SongSnapshot> snap;
    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        snap = impl_->executeCommandLocked(std::make_unique<SetStringNoteCommand>(
            trackIdx, measureIdx, slotIdx, stringIdx, fret, durationSteps, tech));
    }
    if (snap) impl_->syncAudioAndNotify(snap);
}

void TabGrooveFacade::clearStringNote(int trackIdx, int measureIdx, int slotIdx, int stringIdx) {
    std::shared_ptr<const SongSnapshot> snap;
    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        snap = impl_->executeCommandLocked(std::make_unique<ClearStringNoteCommand>(
            trackIdx, measureIdx, slotIdx, stringIdx));
    }
    if (snap) impl_->syncAudioAndNotify(snap);
}

void TabGrooveFacade::setDrumHit(int trackIdx, int measureIdx, int slotIdx,
                                 DrumPiece piece, VelocityLevel vel) {
    std::shared_ptr<const SongSnapshot> snap;
    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        snap = impl_->executeCommandLocked(std::make_unique<SetDrumHitCommand>(
            trackIdx, measureIdx, slotIdx, piece, vel));
    }
    if (snap) impl_->syncAudioAndNotify(snap);
}

void TabGrooveFacade::clearDrumHit(int trackIdx, int measureIdx, int slotIdx, DrumPiece piece) {
    std::shared_ptr<const SongSnapshot> snap;
    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        snap = impl_->executeCommandLocked(std::make_unique<ClearDrumHitCommand>(
            trackIdx, measureIdx, slotIdx, piece));
    }
    if (snap) impl_->syncAudioAndNotify(snap);
}

void TabGrooveFacade::clearDrumMeasure(int trackIdx, int measureIdx) {
    std::shared_ptr<const SongSnapshot> snap;
    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        snap = impl_->executeCommandLocked(std::make_unique<ClearDrumMeasureCommand>(
            trackIdx, measureIdx));
    }
    if (snap) impl_->syncAudioAndNotify(snap);
}

/////////混音参数和撤销重做

void TabGrooveFacade::setTrackVolume(int trackIdx, float volume0To1) {
    std::shared_ptr<const SongSnapshot> snap;
    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        auto* track = impl_->trackAtLocked(trackIdx);
        if (!track) return;
        track->setVolume(volume0To1);
        snap = impl_->publishLocked();
    }
    impl_->syncAudioAndNotify(snap);
}

void TabGrooveFacade::setTrackMute(int trackIdx, bool muted) {
    std::shared_ptr<const SongSnapshot> snap;
    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        auto* track = impl_->trackAtLocked(trackIdx);
        if (!track) return;
        track->setMuted(muted);
        snap = impl_->publishLocked();
    }
    impl_->syncAudioAndNotify(snap);
}

void TabGrooveFacade::setTrackSolo(int trackIdx, bool soloed) {
    std::shared_ptr<const SongSnapshot> snap;
    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        auto* track = impl_->trackAtLocked(trackIdx);
        if (!track) return;
        track->setSoloed(soloed);
        snap = impl_->publishLocked();
    }
    impl_->syncAudioAndNotify(snap);
}

void TabGrooveFacade::setTrackEffect(int trackIdx, EffectKind effect, bool enabled) {
    std::shared_ptr<const SongSnapshot> snap;
    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        auto* track = impl_->trackAtLocked(trackIdx);
        if (!track) return;
        track->setEffectEnabled(effect, enabled);
        snap = impl_->publishLocked();
    }
    impl_->syncAudioAndNotify(snap);
}

void TabGrooveFacade::undo() {
    std::shared_ptr<const SongSnapshot> snap;
    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        if (impl_->history.undo(impl_->workingSong)) {
            snap = impl_->publishLocked();
        }
    }
    if (snap) impl_->syncAudioAndNotify(snap);
}

void TabGrooveFacade::redo() {
    std::shared_ptr<const SongSnapshot> snap;
    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        if (impl_->history.redo(impl_->workingSong)) {
            snap = impl_->publishLocked();
        }
    }
    if (snap) impl_->syncAudioAndNotify(snap);
}

////////////播放控制与单音试听

void TabGrooveFacade::play() {
    impl_->audioEngine.play();
}

void TabGrooveFacade::pause() {
    impl_->audioEngine.pause();
}

void TabGrooveFacade::stop() {
    impl_->audioEngine.stop();
}

void TabGrooveFacade::seek(int measureIdx, int slotIdx) {
    impl_->audioEngine.seek(measureIdx, slotIdx);
}

void TabGrooveFacade::setMetronomeEnabled(bool enabled) {
    std::shared_ptr<const SongSnapshot> snap;
    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        impl_->workingSong.metronomeEnabled = enabled;
        snap = impl_->publishLocked();
    }
    impl_->syncAudioAndNotify(snap);
}

PlayheadState TabGrooveFacade::getPlayhead() const {
    return impl_->audioEngine.getPlayhead();
}

void TabGrooveFacade::previewStringNote(int trackIdx, int stringIdx, int fret, Articulation tech) {
    if (fret < 0 || fret > 24) return;
    auto snap = getSnapshot();
    if (!snap || trackIdx < 0 || trackIdx >= static_cast<int>(snap->tracks.size())) return;

    const auto& t = snap->tracks[static_cast<size_t>(trackIdx)];
    if (t.kind == InstrumentKind::DrumKit) return;
    if (stringIdx < 0 || stringIdx >= static_cast<int>(t.tuningMidi.size())) return;

    const int midiNote = t.tuningMidi[static_cast<size_t>(stringIdx)] + fret;
    impl_->audioEngine.previewStringNote(t.kind, midiNote, tech, stringIdx,
                                         t.overdriveEnabled, t.delayEnabled, t.lowPassEnabled);
}

void TabGrooveFacade::previewDrumHit(DrumPiece piece, VelocityLevel vel) {
    impl_->audioEngine.previewDrumHit(piece, vel);
}

///////////////工程存取与导出

void TabGrooveFacade::newProject() {
    impl_->audioEngine.stop();
    std::shared_ptr<const SongSnapshot> snap;
    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        snap = impl_->resetToDefaultProjectLocked();
    }
    impl_->syncAudioAndNotify(snap);
}

Result TabGrooveFacade::loadDemo(int demoIndex) {
    impl_->audioEngine.stop();
    std::shared_ptr<const SongSnapshot> snap;
    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        snap = impl_->populateDemoLocked((demoIndex == 1) ? 1 : 0);
    }
    impl_->syncAudioAndNotify(snap);
    return {true, ""};
}

Result TabGrooveFacade::loadProjectJson(const std::string& utf8Path) {
    SongModel loaded;
    Result res = loadProjectFromJson(utf8Path, loaded);
    if (!res.ok) {
        return res;
    }

    impl_->audioEngine.stop();
    std::shared_ptr<const SongSnapshot> snap;
    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        impl_->history.clear();
        impl_->workingSong = std::move(loaded);
        snap = impl_->publishLocked();
    }
    impl_->syncAudioAndNotify(snap);
    return {true, ""};
}

Result TabGrooveFacade::saveProjectJson(const std::string& utf8Path) {
    auto snap = getSnapshot();
    return saveProjectToJson(*snap, utf8Path);
}

Result TabGrooveFacade::exportWav(const std::string& utf8Path) {
    auto snap = getSnapshot();
    return exportSongToWav(*snap, utf8Path, 44100);
}

Result TabGrooveFacade::exportMidi(const std::string& utf8Path) {
    auto snap = getSnapshot();
    return exportSongToMidi(*snap, utf8Path);
}

void TabGrooveFacade::setOnSongChanged(std::function<void()> callback) {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    impl_->onSongChanged = std::move(callback);
}

}
