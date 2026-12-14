#include "TabGrooveFacade.h"
#include "audio/AudioEngine.h"

#include <cassert>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <vector>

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

    // 4. 测试 Stage 2 增量 Command Pattern Undo / Redo（含同弦截断恢复 + 开闭镲互斥恢复 + 历史截断）
    assert(facade.canUndo());
    facade.undo(); // 撤销 OpenHiHat -> 精确恢复 ClosedHiHat + Kick
    snap = facade.getSnapshot();
    const auto& hitsUndo = snap->tracks[1].drumMeasures[0].slotHits[0];
    assert(hitsUndo.size() == 2);
    assert(hitsUndo[0].piece == DrumPiece::ClosedHiHat || hitsUndo[1].piece == DrumPiece::ClosedHiHat);
    assert(facade.canRedo());
    facade.redo();

    // 验证弦乐同弦截断的精确增量撤销
    facade.setStringNote(0, 1, 0, 2, 5, 8, Articulation::Normal); // [0..7]
    facade.setStringNote(0, 1, 2, 2, 9, 4, Articulation::Slide);  // 截断前音为 2 格
    assert(facade.getSnapshot()->tracks[0].stringMeasures[1].notes[2][0].durationSteps == 2);
    facade.undo(); // 撤销后应完整恢复前音为 8 格、slot=2 恢复为空
    snap = facade.getSnapshot();
    assert(snap->tracks[0].stringMeasures[1].notes[2][0].durationSteps == 8);
    assert(snap->tracks[0].stringMeasures[1].notes[2][2].fret == -1);
    facade.redo();
    assert(facade.getSnapshot()->tracks[0].stringMeasures[1].notes[2][0].durationSteps == 2);
    assert(facade.getSnapshot()->tracks[0].stringMeasures[1].notes[2][2].fret == 9);

    // 验证 BPM / 标题增量撤销
    facade.setBpm(148);
    assert(facade.getSnapshot()->bpm == 148);
    facade.undo();
    assert(facade.getSnapshot()->bpm == 120);

    // 5. 测试 Stage 1 多态音轨：增删小节、3/4 拍切换截断、贝斯 4 弦、非法越界防御
    const int bassIdx = facade.addTrack(InstrumentKind::ElectricBass, "Funk Bass");
    assert(bassIdx == 2);
    facade.addMeasure();
    snap = facade.getSnapshot();
    assert(snap->measureCount == 5);
    assert(snap->tracks[static_cast<size_t>(bassIdx)].stringCount == 4);
    assert(snap->tracks[static_cast<size_t>(bassIdx)].tuningMidi.front() == 43); // 1弦 G2
    assert(snap->tracks[static_cast<size_t>(bassIdx)].stringMeasures.size() == 5);
    assert(snap->tracks[1].drumMeasures.size() == 5);

    // 4/4 -> 3/4 拍号切换：音符时值应自动裁剪至不越过 12 槽边界
    facade.setStringNote(0, 0, 10, 1, 12, 6, Articulation::LetRing); // 4/4 下 slot=10, dur=6 -> [10..15]
    facade.setTimeSignature(3);
    snap = facade.getSnapshot();
    assert(snap->beatsPerBar == 3 && snap->slotsPerBar == 12);
    assert(snap->tracks[0].stringMeasures[0].notes[1][10].durationSteps == 2); // 12 - 10 = 2
    assert(snap->tracks[1].drumMeasures[0].slotHits.size() == 12);

    // 跨类型/越界调用应安全忽略且不崩溃
    facade.setStringNote(1, 0, 0, 0, 5, 4, Articulation::Normal); // 对鼓轨写弦音 -> 忽略
    facade.setDrumHit(0, 0, 0, DrumPiece::Kick, VelocityLevel::Accent); // 对吉他轨写鼓 -> 忽略
    facade.setStringNote(0, 99, 0, 0, 5, 4, Articulation::Normal); // 越界小节 -> 忽略
    facade.clearDrumMeasure(1, 0);
    assert(facade.getSnapshot()->tracks[1].drumMeasures[0].slotHits[0].empty());

    facade.removeLastMeasure();
    assert(facade.getSnapshot()->measureCount == 4);

    // 6. 测试 Stage 3~5：WAV 离线渲染 + SMF Format 1 MIDI 导出 + JSON 存取闭环（含 UTF-8 中文路径）
    assert(facade.loadDemo(0).ok);
    const std::string cnWav = "测试中文导出.tmp.wav";
    const std::string cnMid = "测试中文导出.tmp.mid";
    const std::string cnJson = "测试中文工程.tmp.json";
    const std::string badJson = "损坏工程.tmp.json";

    assert(facade.exportWav(cnWav).ok);
    assert(std::filesystem::file_size(std::filesystem::u8path(cnWav)) > 44100 * 4); // 至少大于 1 秒立体声 PCM

    // 验证 SMF Format 1 MIDI 文件头（MThd + Format 1 + 4轨(1 Tempo + 3乐器) + PPQ=480）
    assert(facade.exportMidi(cnMid).ok);
    {
        std::ifstream midIn(std::filesystem::u8path(cnMid), std::ios::binary);
        assert(midIn.is_open());
        std::vector<unsigned char> bytes((std::istreambuf_iterator<char>(midIn)),
                                         std::istreambuf_iterator<char>());
        assert(bytes.size() > 200);
        assert(bytes[0] == 'M' && bytes[1] == 'T' && bytes[2] == 'h' && bytes[3] == 'd');
        assert(bytes[8] == 0x00 && bytes[9] == 0x01);   // Format 1
        assert(bytes[10] == 0x00 && bytes[11] == 0x04); // 1 Meta + 3 Tracks
        assert(bytes[12] == 0x01 && bytes[13] == 0xE0); // PPQ = 480
    }

    // 验证 JSON 工程保存与无损加载回环（含曲谱音符、鼓点、混音与效果器开关）
    facade.setTitle("中文测试摇滚工程");
    facade.setBpm(132);
    facade.setTrackEffect(0, EffectKind::Delay, true);
    assert(facade.saveProjectJson(cnJson).ok);

    facade.newProject();
    assert(facade.getSnapshot()->bpm == 120);
    assert(facade.loadProjectJson(cnJson).ok);
    snap = facade.getSnapshot();
    assert(snap->title == "中文测试摇滚工程");
    assert(snap->bpm == 132);
    assert(snap->tracks.size() == 3);
    assert(snap->tracks[0].delayEnabled == true);
    assert(snap->tracks[0].stringMeasures[0].notes[5][0].fret == 0);
    assert(!snap->tracks[2].drumMeasures[0].slotHits[0].empty());

    // 验证损坏 JSON 的 Fail-Soft 容错（不得崩溃，且保持当前工程不被破坏）
    {
        std::ofstream badOut(std::filesystem::u8path(badJson), std::ios::binary);
        badOut << "{ invalid json !!!";
    }
    const Result badRes = facade.loadProjectJson(badJson);
    assert(!badRes.ok && !badRes.message.empty());
    assert(facade.getSnapshot()->title == "中文测试摇滚工程");

    std::filesystem::remove(std::filesystem::u8path(cnWav));
    std::filesystem::remove(std::filesystem::u8path(cnMid));
    std::filesystem::remove(std::filesystem::u8path(cnJson));
    std::filesystem::remove(std::filesystem::u8path(badJson));

    // 7. 测试 Stage 4 实时音频引擎（确定性渲染块、节拍器、播放头精确推进、单音即时试听）
    {
        assert(facade.loadDemo(0).ok);
        facade.setMetronomeEnabled(true);
        AudioEngine engine(44100);
        engine.updateSnapshot(facade.getSnapshot());

        // 停止状态下触发单音试听，应立刻产生非零且有限的立体声 PCM
        engine.previewDrumHit(DrumPiece::Snare, VelocityLevel::Accent);
        engine.previewStringNote(InstrumentKind::ElectricGuitar, 52, Articulation::Normal, 5,
                                 true, false, false);
        std::vector<float> buf(2048 * 2, 0.0f);
        engine.renderFramesForTest(buf.data(), 2048);
        float previewPeak = 0.0f;
        for (float v : buf) {
            assert(std::isfinite(v));
            previewPeak = std::max(previewPeak, std::fabs(v));
        }
        assert(previewPeak > 0.01f);

        // 启动播放并渲染 0.5 秒（120 BPM 下刚好推进 4 个十六分槽 = 1 拍）
        engine.seek(0, 0);
        engine.play();
        std::vector<float> playBuf(22050 * 2, 0.0f);
        engine.renderFramesForTest(playBuf.data(), 22050);
        float playPeak = 0.0f;
        for (float v : playBuf) {
            assert(std::isfinite(v));
            assert(v >= -1.0f && v <= 1.0f);
            playPeak = std::max(playPeak, std::fabs(v));
        }
        assert(playPeak > 0.05f);

        const PlayheadState ph = engine.getPlayhead();
        assert(ph.isPlaying);
        assert(ph.currentMeasure == 0 && ph.currentSlot >= 3 && ph.currentSlot <= 4);

        engine.stop();
        const PlayheadState stoppedPh = engine.getPlayhead();
        assert(!stoppedPh.isPlaying && stoppedPh.currentMeasure == 0 && stoppedPh.currentSlot == 0);
    }

    // 生成供试听与 Guitar Pro 验谱的 Demo 1 Golden Artifacts（写到 gitignore 的 default/ 目录）
    assert(facade.loadDemo(0).ok);
    if (std::filesystem::exists(std::filesystem::u8path("default"))) {
        assert(facade.exportWav("default/smoke_test.wav").ok);
        assert(facade.exportMidi("default/smoke_test.mid").ok);
    }

    assert(callbackCount > 0);
    std::cout << "[PASS] TabGroove Stage 1~5 Full Engine (Track + Command + Audio + miniaudio + JSON + MIDI) tests all passed!\n";
    return 0;
}
