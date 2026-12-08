#include "TabGrooveFacade.h"
#include <cassert>
#include <filesystem>
#include <iostream>

int main() {
    using namespace tabgroove;

    TabGrooveFacade facade;
    int callbackCount = 0;
    facade.setOnSongChanged([&]() { ++callbackCount; });

    // 1. 测试新建默认双轨 4 小节状态与最小保留下限
    facade.newProject();
    auto snap = facade.getSnapshot();
    assert(snap->measureCount == 4);
    assert(snap->slotsPerBar == 16);
    assert(snap->tracks.size() == 2);
    assert(snap->tracks[0].stringCount == 6);
    assert(snap->tracks[0].tuningMidi.front() == 64); // stringIdx 0 = 1弦 e4
    assert(snap->tracks[0].overdriveEnabled == true);

    facade.removeTrack(0);
    facade.removeTrack(0); // 只剩 1 条轨时应安全忽略
    assert(facade.getSnapshot()->tracks.size() == 1);

    facade.newProject();

    // 2. 测试吉他同弦单音自动截断与不跨小节自动裁剪
    facade.setStringNote(0, 0, 0, 0, 5, 8, Articulation::Normal);  // [0..7]
    facade.setStringNote(0, 0, 3, 0, 7, 16, Articulation::Slide);  // 截断前音为3格，自身裁剪为 16-3=13格
    snap = facade.getSnapshot();
    const auto& row0 = snap->tracks[0].stringMeasures[0].notes[0];
    assert(row0[0].fret == 5 && row0[0].durationSteps == 3);
    assert(row0[3].fret == 7 && row0[3].durationSteps == 13);

    // 3. 测试爵士鼓同槽开闭镲互斥、异鼓件同槽共存与五线谱 step 坐标
    facade.setDrumHit(1, 0, 0, DrumPiece::ClosedHiHat, VelocityLevel::Normal);
    facade.setDrumHit(1, 0, 0, DrumPiece::Kick, VelocityLevel::Accent);
    facade.setDrumHit(1, 0, 0, DrumPiece::OpenHiHat, VelocityLevel::Normal); // 应自动替换同槽闭镲
    snap = facade.getSnapshot();
    const auto& hits0 = snap->tracks[1].drumMeasures[0].slotHits[0];
    assert(hits0.size() == 2);
    assert(drumPieceStaffStep(DrumPiece::Crash) == 0);
    assert(drumPieceStaffStep(DrumPiece::Kick) == 9);

    // 4. 测试 Undo / Redo
    assert(facade.canUndo());
    facade.undo(); // 撤销 OpenHiHat -> 恢复 ClosedHiHat + Kick
    assert(facade.canRedo());
    facade.redo();

    // 5. 测试 UTF-8 中文路径导出读写
    const std::string cnWav = "测试中文导出.tmp.wav";
    const std::string cnMid = "测试中文导出.tmp.mid";
    assert(facade.exportWav(cnWav).ok);
    assert(facade.exportMidi(cnMid).ok);
    std::filesystem::remove(std::filesystem::u8path(cnWav));
    std::filesystem::remove(std::filesystem::u8path(cnMid));

    assert(callbackCount > 0);
    std::cout << "[PASS] TabGroove core contract & interactive Stub tests all passed!\n";
    return 0;
}
