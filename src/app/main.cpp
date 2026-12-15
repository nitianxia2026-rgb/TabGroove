#include "TabGrooveFacade.h"
#include "ui/MainWindow.h"
#include <QApplication>

int main(int argc, char* argv[]) {
    QApplication app(argc, argv);
    tabgroove::TabGrooveFacade facade;
    tabgroove::MainWindow window(facade);
    window.show();
    return app.exec();
}


/*
main()  [src/app/main.cpp]
 ├── TabGrooveFacade facade            ← 对外唯一门面（只暴露纯 C++ 接口）
 │    └── unique_ptr<Impl> impl_       ← PImpl 防火墙 [src/core/TabGrooveFacade.cpp]
 │         ├── SongModel workingSong   ← 唯一“可变真值”曲谱
 │         │    └── vector<unique_ptr<Track>> tracks   (多态：StringTrack / DrumTrack)
 │         ├── shared_ptr<const SongSnapshot> publishedSnapshot  ← 不可变只读快照
 │         ├── //CommandHistory history  ← Undo/Redo 双栈
 │         │    └── vector<unique_ptr<EditCommand>> undoStack_ / redoStack_
 │         ├── AudioEngine audioEngine ← 实时音频引擎 [src/audio/AudioEngine.h]
 │         │    ├── shared_ptr<const SongSnapshot> activeSnapshot_
 │         │    ├── unique_ptr<RigSet> rigSet_
 │         │    │    └── vector<TrackRig> (每轨 1 个 unique_ptr<Instrument> + 3 个 AudioEffect)
 │         │    └── array<unique_ptr<Instrument>, 4> previewInstruments_  (试听池)
 │         └── function<void()> onSongChanged  ← 通知 UI 刷新的回调
 │
 └── MainWindow window(facade)         ← UI 只持有 TabGrooveFacade& 引用，不碰任何内部类
*/