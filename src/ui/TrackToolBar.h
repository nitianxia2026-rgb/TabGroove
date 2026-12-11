#pragma once
#include "DataTypes.h"
#include <QWidget>

namespace tabgroove {

class TabGrooveFacade;


// 轨道专属编辑工具栏抽象基类（多态体系 1）
class TrackToolBarWidget : public QWidget {
    Q_OBJECT
public:
    explicit TrackToolBarWidget(QWidget* parent = nullptr);
    ~TrackToolBarWidget() override = default;

    virtual void resetToolState() = 0;//纯虚函数，多态
};


// 弦乐（6弦吉他 / 4弦贝斯）工具栏：时值选择 + 演奏技巧选择
class StringToolBarWidget : public TrackToolBarWidget {
    Q_OBJECT
public:
    explicit StringToolBarWidget(QWidget* parent = nullptr);

    void resetToolState() override;//多态继承基类TrackTool的方法要重写

    int selectedDurationSteps() const { return durationSteps_; }
    Articulation selectedArticulation() const { return articulation_; }

signals:
    void deleteSelectedNoteRequested();

private:
    int durationSteps_ = 4; // 默认四分音符(4格)
    Articulation articulation_ = Articulation::Normal;
};

// 爵士鼓工具栏：默认敲击力度 + 踩镲开闭模式 + 清空当前小节
class DrumToolBarWidget : public TrackToolBarWidget {
    Q_OBJECT
public:
    explicit DrumToolBarWidget(QWidget* parent = nullptr);

    void resetToolState() override;//多态重写
    VelocityLevel selectedVelocity() const { return velocity_; }
    bool isOpenHiHatMode() const { return openHiHatMode_; }

signals:
    void clearCurrentMeasureRequested();

private:
    VelocityLevel velocity_ = VelocityLevel::Normal;
    bool openHiHatMode_ = false;
};

} // namespace tabgroove
