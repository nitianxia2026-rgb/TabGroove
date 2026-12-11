#pragma once
#include "TabGrooveFacade.h"
#include <QWidget>
#include <memory>

class QTimer;

namespace tabgroove {

class StringToolBarWidget;
class DrumToolBarWidget;

// 乐谱自绘画布抽象基类（多态体系 2）
class ScoreCanvasWidget : public QWidget {
    Q_OBJECT
public:
    explicit ScoreCanvasWidget(TabGrooveFacade& facade, QWidget* parent = nullptr);
    ~ScoreCanvasWidget() override = default;

    void setTrackIndex(int trackIdx);
    void setPlayheadState(const PlayheadState& state);
    int currentMeasureIndex() const { return cursorMeasure_; }
    int playheadPixelX() const;

    virtual void refreshCanvasSize();

protected:
    void paintEvent(QPaintEvent* event) override;
    virtual void paintScore(QPainter& painter, const SongSnapshot& song, const TrackSnapshot& track) = 0;

    static constexpr int kLeftMargin = 96;
    static constexpr int kTopMargin = 48;
    static constexpr int kSlotWidth = 28;

    TabGrooveFacade& facade_;
    int trackIdx_ = 0;
    int cursorMeasure_ = 0;
    int cursorSlot_ = 0;
    PlayheadState playhead_;
};

// 吉他(6线) / 贝斯(4线) 动态弦数 TAB 画布
class TabCanvasWidget : public ScoreCanvasWidget {
    Q_OBJECT
public:
    TabCanvasWidget(TabGrooveFacade& facade, StringToolBarWidget* toolBar, QWidget* parent = nullptr);
    void deleteSelectedNote();

protected:
    void paintScore(QPainter& painter, const SongSnapshot& song, const TrackSnapshot& track) override;
    void mousePressEvent(QMouseEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;

private:
    void resetFretCombo();

    StringToolBarWidget* toolBar_ = nullptr;
    int cursorString_ = 0;
    QTimer* fretComboTimer_ = nullptr; // 400ms 单次计时器：判定 10~24 双位数品位连输
    int pendingFretDigit_ = -1;        // 上一次敲下的个位数字(-1 表示无待合并输入)
    int pendingMeasure_ = -1;
    int pendingSlot_ = -1;
    int pendingString_ = -1;
};

// 正统 5 线爵士鼓打击乐谱画布
class DrumStaffCanvasWidget : public ScoreCanvasWidget {
    Q_OBJECT
public:
    DrumStaffCanvasWidget(TabGrooveFacade& facade, DrumToolBarWidget* toolBar, QWidget* parent = nullptr);

protected:
    void paintScore(QPainter& painter, const SongSnapshot& song, const TrackSnapshot& track) override;
    void mousePressEvent(QMouseEvent* event) override;

private:
    DrumToolBarWidget* toolBar_ = nullptr;
    static constexpr int kHalfStepPx = 14; // 相邻谱线间距 = 28px
};

} // namespace tabgroove
