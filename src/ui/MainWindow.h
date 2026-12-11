#pragma once
#include "TabGrooveFacade.h"
#include "ui/UiPreferences.h"

#include <QMainWindow>
class QMenu;//下拉菜单
class QComboBox;//下拉选择框
class QLabel;//文字标签
class QListWidget;//竖排文字列表框
class QPushButton;//添加按钮
class QScrollArea;//带滚动条的容器
class QSpinBox;//带上下箭头的数字框
class QStackedWidget;//叠放着好几个工具栏
class QTimer;//定时器

namespace tabgroove {
class TrackSidebar;
class StringToolBarWidget;
class DrumToolBarWidget;
class TabCanvasWidget;
class DrumStaffCanvasWidget;

class MainWindow : public QMainWindow {//公有继承Qt的标准主窗口类
    Q_OBJECT
public:
    explicit MainWindow(TabGrooveFacade& facade, QWidget* parent = nullptr);

private:
    void rebuildUiFromSnapshot();//数据变了时，拿队长最新曲谱快照，把顶部按钮、BPM、拍号、轨道列表全部刷新同步。
    void onSelectedTrackChanged(int row);//用户点击左边第 row 条轨道时，切换对应的工具栏和乐谱画布（吉他 ↔ 鼓）。
    void onPlayheadTick();//每 30 毫秒闹钟响一次时调用，问引擎“播到哪一格了”，更新红色播放头线。
    void openProjectPath(const QString& filePath);//打开指定路径的.json文件
    void refreshRecentMenu();//把历史记录刷新到下拉菜单

    TabGrooveFacade& facade_;
    UiPreferences prefs_;
    int selectedTrackIdx_ = 0;

    QPushButton* undoBtn_ = nullptr;//撤销（按钮）
    QPushButton* redoBtn_ = nullptr;//重做
    QPushButton* playBtn_ = nullptr;//播放
    QSpinBox* bpmSpin_ = nullptr;//BPM
    QComboBox* timeSigBox_ = nullptr;//拍号
    QPushButton* metronomeBtn_ = nullptr;//节拍器
    QPushButton* delBarBtn_ = nullptr;//减一小节
    QLabel* positionLabel_ = nullptr;//位置标签
    QMenu* recentMenu_=nullptr;//指向最近打开的下拉菜单

    TrackSidebar* trackSidebar_ = nullptr;//轨道列表
    QStackedWidget* toolBarStack_ = nullptr;//工具栏
    StringToolBarWidget* stringToolBar_ = nullptr;//弦乐工具栏
    DrumToolBarWidget* drumToolBar_ = nullptr;//鼓工具栏

    QScrollArea* canvasScroll_ = nullptr;//滚动条容器（多态）
    TabCanvasWidget* tabCanvas_ = nullptr;//六线四线画布
    DrumStaffCanvasWidget* drumCanvas_ = nullptr;//五线谱

    QTimer* playheadTimer_ = nullptr;
};

} // namespace tabgroove
