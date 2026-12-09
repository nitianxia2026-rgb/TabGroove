#include "ui/MainWindow.h"
#include "ui/ScoreCanvas.h"
#include "ui/TrackToolBar.h"

#include <QComboBox>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QScrollArea>
#include <QShortcut>
#include <QSpinBox>
#include <QStackedWidget>
#include <QTimer>
#include <QVBoxLayout>
#include <algorithm>

#include<QAction>
#include<QFileInfo>
#include<QMenu>

namespace tabgroove {

MainWindow::MainWindow(TabGrooveFacade& facade, QWidget* parent)
    : QMainWindow(parent), facade_(facade) {
    resize(1280, 760);
    prefs_.load();

    auto* central = new QWidget(this);
    auto* rootVBox = new QVBoxLayout(central);
    rootVBox->setContentsMargins(10, 8, 10, 8);
    rootVBox->setSpacing(6);

    // 1. 顶部传输与文件控制栏（起始骨架；TODO(刘翔宇): 拆分并完善 TransportBar / 轨道混音卡片控件）
    auto* topBar = new QHBoxLayout();
    auto* newBtn = new QPushButton(QStringLiteral("新建"), this);
    auto* openBtn = new QPushButton(QStringLiteral("打开 .json"), this);
    auto* recentBtn =new QPushButton(QStringLiteral("最近打开"),this);//造一个按钮
    recentMenu_= new QMenu(recentBtn);//造下拉菜单，归按钮管
    recentBtn->setMenu(recentMenu_);//把菜单挂到按钮上面
    auto* saveBtn = new QPushButton(QStringLiteral("保存 .json"), this);
    auto* demoBox = new QComboBox(this);
    demoBox->addItem(QStringLiteral("Demo 1: Rock Riff"));
    demoBox->addItem(QStringLiteral("Demo 2: Jazz-Funk Groove"));
    auto* wavBtn = new QPushButton(QStringLiteral("导出 .wav"), this);
    auto* midBtn = new QPushButton(QStringLiteral("导出 .mid"), this);

    undoBtn_ = new QPushButton(QStringLiteral("撤销"), this);
    redoBtn_ = new QPushButton(QStringLiteral("重做"), this);
    playBtn_ = new QPushButton(QStringLiteral("▶ 播放"), this);
    auto* stopBtn = new QPushButton(QStringLiteral("⏹ 停止"), this);

    bpmSpin_ = new QSpinBox(this);
    bpmSpin_->setRange(40, 240);
    bpmSpin_->setPrefix(QStringLiteral("BPM "));

    timeSigBox_ = new QComboBox(this);
    timeSigBox_->addItem(QStringLiteral("4/4 拍"), 4);
    timeSigBox_->addItem(QStringLiteral("3/4 拍"), 3);

    metronomeBtn_ = new QPushButton(QStringLiteral("节拍器: 关"), this);
    metronomeBtn_->setCheckable(true);
    auto* addBarBtn = new QPushButton(QStringLiteral("+ 小节"), this);
     delBarBtn_= new QPushButton(QStringLiteral("- 小节"), this);
    positionLabel_ = new QLabel(QStringLiteral("Bar 01 : Slot 01"), this);

    topBar->addWidget(newBtn);
    topBar->addWidget(openBtn);
    topBar->addWidget(recentBtn);
    topBar->addWidget(saveBtn);
    topBar->addWidget(demoBox);
    topBar->addWidget(wavBtn);
    topBar->addWidget(midBtn);
    topBar->addSpacing(12);
    topBar->addWidget(undoBtn_);
    topBar->addWidget(redoBtn_);
    topBar->addSpacing(12);
    topBar->addWidget(playBtn_);
    topBar->addWidget(stopBtn);
    topBar->addWidget(bpmSpin_);

    topBar->addWidget(timeSigBox_);
    topBar->addWidget(metronomeBtn_);

    topBar->addWidget(addBarBtn);
    topBar->addWidget(delBarBtn_);
    topBar->addStretch();
    topBar->addWidget(positionLabel_);
    rootVBox->addLayout(topBar);

    // 2. 下部左右分区：左侧轨道栏 + 右侧(多态工具栏 + 单轨横向滚动乐谱画布)
    auto* bodyHBox = new QHBoxLayout();

    auto* leftPanel = new QWidget(this);
    leftPanel->setFixedWidth(250);
    auto* leftVBox = new QVBoxLayout(leftPanel);
    leftVBox->setContentsMargins(0, 0, 0, 0);
    auto* addGtrBtn = new QPushButton(QStringLiteral("+ 新增电吉他轨"), leftPanel);
    auto* addBassBtn = new QPushButton(QStringLiteral("+ 新增电贝斯轨"), leftPanel);
    auto* addDrumBtn = new QPushButton(QStringLiteral("+ 新增爵士鼓轨"), leftPanel);
    trackList_ = new QListWidget(leftPanel);
    // TODO(刘翔宇): 将左侧列表升级为包含 [音量滑块 + M + S + OD/DLY/LPF 三个效果器开关 + 删除按钮] 的轨道卡片面板
    leftVBox->addWidget(addGtrBtn);
    leftVBox->addWidget(addBassBtn);
    leftVBox->addWidget(addDrumBtn);
    leftVBox->addWidget(trackList_, 1);
    bodyHBox->addWidget(leftPanel);

    auto* rightVBox = new QVBoxLayout();
    toolBarStack_ = new QStackedWidget(this);
    stringToolBar_ = new StringToolBarWidget(this);
    drumToolBar_ = new DrumToolBarWidget(this);
    toolBarStack_->addWidget(stringToolBar_);
    toolBarStack_->addWidget(drumToolBar_);
    rightVBox->addWidget(toolBarStack_);

    canvasScroll_ = new QScrollArea(this);
    canvasScroll_->setWidgetResizable(true);
    tabCanvas_ = new TabCanvasWidget(facade_, stringToolBar_, this);
    drumCanvas_ = new DrumStaffCanvasWidget(facade_, drumToolBar_, this);
    drumCanvas_->hide();
    canvasScroll_->setWidget(tabCanvas_);
    rightVBox->addWidget(canvasScroll_, 1);

    bodyHBox->addLayout(rightVBox, 1);
    rootVBox->addLayout(bodyHBox, 1);
    setCentralWidget(central);

    // 信号槽连接
    connect(newBtn, &QPushButton::clicked, this, [this]() { facade_.newProject(); });
    connect(demoBox, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int idx) {
        facade_.loadDemo(idx);
    });
    connect(openBtn, &QPushButton::clicked, this, [this]() {
        const QString p = QFileDialog::getOpenFileName(this, QStringLiteral("打开工程"), QString(),
                                                       QStringLiteral("JSON Project (*.json)"));
        if (p.isEmpty()) return;
        openProjectPath(p);

    });
    connect(saveBtn, &QPushButton::clicked, this, [this]() {
        const QString p = QFileDialog::getSaveFileName(this, QStringLiteral("保存工程"), QStringLiteral("song.json"),
                                                       QStringLiteral("JSON Project (*.json)"));
        if (p.isEmpty()) return;
        const std::string utf8 = p.toUtf8().toStdString();
        Result r = facade_.saveProjectJson(utf8);
        if (!r.ok) QMessageBox::warning(this, QStringLiteral("保存失败"), QString::fromUtf8(r.message.c_str()));
        else {
            prefs_.addRecentFile(utf8); // 记进 ui_config.cfg
            refreshRecentMenu();        // 顺手刷新顶部“最近打开”菜单
        }
    });
    connect(wavBtn, &QPushButton::clicked, this, [this]() {
        const QString p = QFileDialog::getSaveFileName(this, QStringLiteral("导出 WAV"), QStringLiteral("export.wav"),
                                                       QStringLiteral("WAV Audio (*.wav)"));
        if (p.isEmpty()) return;
        Result r = facade_.exportWav(p.toUtf8().toStdString());
        if (!r.ok) QMessageBox::warning(this, QStringLiteral("导出失败"), QString::fromUtf8(r.message.c_str()));
    });
    connect(midBtn, &QPushButton::clicked, this, [this]() {
        const QString p = QFileDialog::getSaveFileName(this, QStringLiteral("导出 MIDI"), QStringLiteral("export.mid"),
                                                       QStringLiteral("Standard MIDI (*.mid)"));
        if (p.isEmpty()) return;
        Result r = facade_.exportMidi(p.toUtf8().toStdString());
        if (!r.ok) QMessageBox::warning(this, QStringLiteral("导出失败"), QString::fromUtf8(r.message.c_str()));
    });

    connect(undoBtn_, &QPushButton::clicked, this, [this]() { facade_.undo(); });
    connect(redoBtn_, &QPushButton::clicked, this, [this]() { facade_.redo(); });
    connect(addBarBtn, &QPushButton::clicked, this, [this]() { facade_.addMeasure(); });
    connect(delBarBtn_, &QPushButton::clicked, this, [this]() { facade_.removeLastMeasure(); });

    connect(playBtn_, &QPushButton::clicked, this, [this]() {
        if (facade_.getPlayhead().isPlaying) facade_.pause();
        else facade_.play();
    });
    connect(stopBtn, &QPushButton::clicked, this, [this]() { facade_.stop(); });
    connect(bpmSpin_, QOverload<int>::of(&QSpinBox::valueChanged), this, [this](int v) {
        facade_.setBpm(v);
    });

    connect(timeSigBox_, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int idx) {
        int beats = timeSigBox_->itemData(idx).toInt();
        facade_.setTimeSignature(beats);
    });
    connect(metronomeBtn_, &QPushButton::toggled, this, [this](bool on) {
        metronomeBtn_->setText(on ? QStringLiteral("节拍器: 开") : QStringLiteral("节拍器: 关"));
        facade_.setMetronomeEnabled(on);
    });//衔接上信号器


    connect(addGtrBtn, &QPushButton::clicked, this, [this]() {
        selectedTrackIdx_ = facade_.addTrack(InstrumentKind::ElectricGuitar, "过载电吉他");
    });
    connect(addBassBtn, &QPushButton::clicked, this, [this]() {
        selectedTrackIdx_ = facade_.addTrack(InstrumentKind::ElectricBass, "电贝斯");
    });
    connect(addDrumBtn, &QPushButton::clicked, this, [this]() {
        selectedTrackIdx_ = facade_.addTrack(InstrumentKind::DrumKit, "标准爵士鼓");
    });
    connect(trackList_, &QListWidget::currentRowChanged, this, &MainWindow::onSelectedTrackChanged);

    connect(stringToolBar_, &StringToolBarWidget::deleteSelectedNoteRequested, this, [this]() {
        tabCanvas_->deleteSelectedNote();
    });
    connect(drumToolBar_, &DrumToolBarWidget::clearCurrentMeasureRequested, this, [this]() {
        facade_.clearDrumMeasure(selectedTrackIdx_, drumCanvas_->currentMeasureIndex());
    });

    // 常用快捷键：Space 播放/暂停，Ctrl+Z 撤销，Ctrl+Y 重做
    new QShortcut(QKeySequence(Qt::Key_Space), this, [this]() { playBtn_->click(); });
    new QShortcut(QKeySequence::Undo, this, [this]() { facade_.undo(); });
    new QShortcut(QKeySequence::Redo, this, [this]() { facade_.redo(); });

    facade_.setOnSongChanged([this]() { rebuildUiFromSnapshot(); });
    refreshRecentMenu();
    rebuildUiFromSnapshot();

    // 30ms 主线程定时器轮询播放头状态（零跨线程回调风险）
    playheadTimer_ = new QTimer(this);
    playheadTimer_->setInterval(30);
    connect(playheadTimer_, &QTimer::timeout, this, &MainWindow::onPlayheadTick);
    playheadTimer_->start();
}

void MainWindow::rebuildUiFromSnapshot() {
    auto snap = facade_.getSnapshot();
    if (!snap) return;

    setWindowTitle(QStringLiteral("TabGroove - %1").arg(QString::fromUtf8(snap->title.c_str())));
    bpmSpin_->blockSignals(true);
    bpmSpin_->setValue(snap->bpm);
    bpmSpin_->blockSignals(false);

    undoBtn_->setEnabled(facade_.canUndo());
    redoBtn_->setEnabled(facade_.canRedo());
    timeSigBox_->blockSignals(true);
    timeSigBox_->setCurrentIndex(snap->beatsPerBar == 3 ? 1 : 0);
    timeSigBox_->blockSignals(false);

    metronomeBtn_->blockSignals(true);
    metronomeBtn_->setChecked(snap->metronomeEnabled);
    metronomeBtn_->setText(snap->metronomeEnabled ? QStringLiteral("节拍器: 开")
                                                  : QStringLiteral("节拍器: 关"));
    metronomeBtn_->blockSignals(false);

    delBarBtn_->setEnabled(snap->measureCount > 1); // 只剩 1 小节时按钮变灰防误删

    selectedTrackIdx_ = std::clamp(selectedTrackIdx_, 0, std::max(0, static_cast<int>(snap->tracks.size()) - 1));

    trackList_->blockSignals(true);
    trackList_->clear();
    for (int i = 0; i < static_cast<int>(snap->tracks.size()); ++i) {
        const auto& t = snap->tracks[static_cast<size_t>(i)];
        QString tag = QStringLiteral(" [6弦]");
        if (t.kind == InstrumentKind::ElectricBass) tag = QStringLiteral(" [4弦]");
        else if (t.kind == InstrumentKind::DrumKit) tag = QStringLiteral(" [5线鼓谱]");
        trackList_->addItem(QString::fromUtf8(t.name.c_str()) + tag);
    }
    trackList_->setCurrentRow(selectedTrackIdx_);
    trackList_->blockSignals(false);

    onSelectedTrackChanged(selectedTrackIdx_);
}

void MainWindow::onSelectedTrackChanged(int row) {
    auto snap = facade_.getSnapshot();
    if (!snap || row < 0 || row >= static_cast<int>(snap->tracks.size())) return;
    selectedTrackIdx_ = row;

    const auto& track = snap->tracks[static_cast<size_t>(row)];
    if (track.kind == InstrumentKind::DrumKit) {
        toolBarStack_->setCurrentWidget(drumToolBar_);
        if (canvasScroll_->widget() != drumCanvas_) {
            QWidget* prev = canvasScroll_->takeWidget();
            if (prev != nullptr) {
                prev->hide();
            }
            drumCanvas_->setParent(canvasScroll_);
            canvasScroll_->setWidget(drumCanvas_);
        }
        drumCanvas_->setTrackIndex(row);
        drumCanvas_->show();
    } else {
        toolBarStack_->setCurrentWidget(stringToolBar_);
        if (canvasScroll_->widget() != tabCanvas_) {
            QWidget* prev = canvasScroll_->takeWidget();
            if (prev != nullptr) {
                prev->hide();
            }
            tabCanvas_->setParent(canvasScroll_);
            canvasScroll_->setWidget(tabCanvas_);
        }
        tabCanvas_->setTrackIndex(row);
        tabCanvas_->show();
    }
}

void MainWindow::onPlayheadTick() {
    const PlayheadState st = facade_.getPlayhead();
    playBtn_->setText(st.isPlaying ? QStringLiteral("⏸ 暂停") : QStringLiteral("▶ 播放"));
    positionLabel_->setText(QStringLiteral("Bar %1 : Slot %2")
                                .arg(st.currentMeasure + 1, 2, 10, QChar('0'))
                                .arg(st.currentSlot + 1, 2, 10, QChar('0')));

    if (auto* canvas = qobject_cast<ScoreCanvasWidget*>(canvasScroll_->widget())) {
        canvas->setPlayheadState(st);
        if (st.isPlaying) {
            canvasScroll_->ensureVisible(canvas->playheadPixelX(), 120, 120, 20);
        }
    }
}
void MainWindow::openProjectPath(const QString& filePath) {
    // 铁律：Qt 字符串转 UTF-8 传给引擎，兼容 Windows 中文路径
    const std::string utf8 = filePath.toUtf8().toStdString();
    Result r = facade_.loadProjectJson(utf8);
    if (!r.ok) {
        QMessageBox::warning(this, QStringLiteral("打开失败"),
                             QString::fromUtf8(r.message.c_str()));
    } else {
        prefs_.addRecentFile(utf8); // 写入本地 ui_config.cfg
        refreshRecentMenu();        // 刷新菜单显示
    }
}

void MainWindow::refreshRecentMenu() {
    recentMenu_->clear(); // 先清空旧选项，防重复
    const auto& files = prefs_.recentFiles(); // 取出历史路径列表

    if (files.empty()) {
        QAction* emptyAct = recentMenu_->addAction(QStringLiteral("（暂无最近打开记录）"));
        emptyAct->setEnabled(false); // 没记录时显示灰色不可点
        return;
    }

    for (const std::string& utf8Path : files) {
        QString qpath = QString::fromUtf8(utf8Path.c_str()); // 转回 Qt 字符串
        QFileInfo info(qpath);                               // 提取文件名
        QAction* act = recentMenu_->addAction(info.fileName()); // 菜单加一行
        act->setToolTip(qpath);                              // 鼠标放上去显示完整路径

        // 点击这一行菜单时，调用 openProjectPath 打开它
        connect(act, &QAction::triggered, this, [this, qpath]() {
            openProjectPath(qpath);
        });
    }
}
} // namespace tabgroove
