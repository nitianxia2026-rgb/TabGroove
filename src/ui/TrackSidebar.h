#pragma once
#include "TabGrooveFacade.h"
#include<Qwidget>//两个类都继承自Qwidget
#include<vector>
//前置声明一下需要使用到的Qt控件类
class QLabel;//纯文字标签
class QPushButton;//按钮
class QScrollArea;//带滚动条 的容器哦
class QSlider;//左右拖动的滑块
class QVBoxLayout;//竖直排版托盘

namespace tabgroove{
//子类：单条轨道混音卡片
class TrackCardWidget:public QWidget{
    Q_OBJECT
public:
    explicit TrackCardWidget(int trackIdx,QWidget*parent=nullptr);//构造函数声明，每次创建一张新轨道卡片，自动调用
    //刷新卡片功能，更新自己的轨道编号，只读快照，亮度控制，允不允许删除
    void updateFromSnapshot(int trackIdx,const TrackSnapshot& track,bool selected,bool canDelete);
    InstrumentKind instrumentKind()const{return kind_;}//查询乐器功能，只能查询，不能修改
//signals，Qt自带的对讲机频道列表
//自定义信号，用户点击卡片按钮上的滑块或者按钮时候，通知TrackSidebar

signals:
    void selectedRequested(int trackIdx);//点卡片，通知主窗口把右边画布切到第 trackIdx 条轨
    void deleteRequested(int trackIdx);//点x，调队长接口 facade_.removeTrack(trackIdx)
    void volumeChanged(int trackIdx, float volume0To1);//左右拖动音量滑块，调 facade_.setTrackVolume(trackIdx, volume0To1)
    void muteToggled(int trackIdx, bool muted);//点静音开关M，调 facade_.setTrackMute(trackIdx, muted)
    void soloToggled(int trackIdx, bool soloed);//点S独奏开关，调 facade_.setTrackSolo(trackIdx, soloed)
    void effectToggled(int trackIdx, EffectKind effect, bool enabled);//点击OD，DLY,LPF，调facade_.setTrackEffect(trackIdx, effect, enabled)

protected:
    //点击卡片空白处
    void mousePressEvent(QMouseEvent* event) override;

private:
    int trackIdx_ = 0;                                    // 当前是第几条轨道
    InstrumentKind kind_ = InstrumentKind::ElectricGuitar;// 当前乐器类型

    QLabel* titleLabel_ = nullptr;    // 轨道名 + 乐器标签
    QPushButton* deleteBtn_ = nullptr;// 右上角 × 删除按钮
    QSlider* volumeSlider_ = nullptr; // 音量滑块 (0..100)
    QLabel* volumeLabel_ = nullptr;   // 右侧百分比文字 ("80%")
    QPushButton* muteBtn_ = nullptr;  // M 静音开关
    QPushButton* soloBtn_ = nullptr;  // S 独奏开关
    QPushButton* odBtn_ = nullptr;    // OD 失真开关
    QPushButton* dlyBtn_ = nullptr;   // DLY 延迟开关
    QPushButton* lpfBtn_ = nullptr;   // LPF 低通开关
};


//类2：左侧轨道混音面板（组合了“4个新增按钮” + “一叠 TrackCardWidget 卡片”）
class TrackSidebar : public QWidget {
    Q_OBJECT
public:
    explicit TrackSidebar(TabGrooveFacade& facade, QWidget* parent = nullptr);

    // 供 MainWindow 调用：根据最新曲谱快照同步所有卡片
    void syncFromSnapshot(const SongSnapshot& song, int selectedTrackIdx);

signals:
    void trackSelected(int trackIdx); // 通知 MainWindow 切换右边画布
    void trackAdded(int newTrackIdx); // 通知 MainWindow 刚新增了轨道

private:
    void rebuildCards(const SongSnapshot& song, int selectedTrackIdx);

    TabGrooveFacade& facade_;             // 队长遥控器引用
    QScrollArea* scrollArea_ = nullptr;   // 轨道多时支持上下滚动
    QWidget* cardsHost_ = nullptr;        // 装卡片的内部画板
    QVBoxLayout* cardsLayout_ = nullptr;  // 竖直排卡片的托盘
    std::vector<TrackCardWidget*> cards_; // STL vector 存所有卡片指针
};
}















