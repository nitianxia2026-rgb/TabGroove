#include "ui/ScoreCanvas.h"
#include "ui/TrackToolBar.h"

#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QTimer>
#include <algorithm>
#include <cmath>

namespace tabgroove {

ScoreCanvasWidget::ScoreCanvasWidget(TabGrooveFacade& facade, QWidget* parent)
    : QWidget(parent), facade_(facade) {
    // 关键：开启 StrongFocus，否则自定义画布无法接收键盘数字与方向键输入
    setFocusPolicy(Qt::StrongFocus);
    setMinimumHeight(340);
}

void ScoreCanvasWidget::setTrackIndex(int trackIdx) {
    trackIdx_ = std::max(0, trackIdx);
    refreshCanvasSize();
    update();
}

void ScoreCanvasWidget::setPlayheadState(const PlayheadState& state) {
    playhead_ = state;
    update();
}

int ScoreCanvasWidget::playheadPixelX() const {
    auto snap = facade_.getSnapshot();
    if (!snap) return kLeftMargin;
    const double totalSlot =
        playhead_.currentMeasure * snap->slotsPerBar + playhead_.currentSlot + playhead_.slotProgress;
    return kLeftMargin + static_cast<int>(totalSlot * kSlotWidth);
}

void ScoreCanvasWidget::refreshCanvasSize() {
    auto snap = facade_.getSnapshot();
    if (!snap) return;
    const int totalSlots = snap->measureCount * snap->slotsPerBar;
    setMinimumWidth(kLeftMargin + totalSlots * kSlotWidth + 80);
}

void ScoreCanvasWidget::paintEvent(QPaintEvent* /*event*/) {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.fillRect(rect(), QColor(250, 250, 248));

    auto snap = facade_.getSnapshot();
    if (!snap || trackIdx_ < 0 || trackIdx_ >= static_cast<int>(snap->tracks.size())) {
        return;
    }
    paintScore(painter, *snap, snap->tracks[static_cast<size_t>(trackIdx_)]);

    // 绘制播放头红线
    const int px = playheadPixelX();
    painter.setPen(QPen(QColor(220, 45, 45), 2));
    painter.drawLine(px, kTopMargin - 16, px, height() - 24);
}

// ============================================================================
// TabCanvasWidget: 吉他 6 线 / 贝斯 4 线 TAB 画布
// ============================================================================
TabCanvasWidget::TabCanvasWidget(TabGrooveFacade& facade, StringToolBarWidget* toolBar, QWidget* parent)
    : ScoreCanvasWidget(facade, parent), toolBar_(toolBar) {
    fretComboTimer_ = new QTimer(this);
    fretComboTimer_->setSingleShot(true); // 单次计时器：400ms 到期响一次即停
    fretComboTimer_->setInterval(400);
    connect(fretComboTimer_, &QTimer::timeout, this, [this]() { resetFretCombo(); });
}

void TabCanvasWidget::resetFretCombo() {
    if (fretComboTimer_) fretComboTimer_->stop();
    pendingFretDigit_ = -1;
    pendingMeasure_ = -1;
    pendingSlot_ = -1;
    pendingString_ = -1;
}

void TabCanvasWidget::deleteSelectedNote() {
    resetFretCombo();
    facade_.clearStringNote(trackIdx_, cursorMeasure_, cursorSlot_, cursorString_);
}

void TabCanvasWidget::paintScore(QPainter& painter, const SongSnapshot& song, const TrackSnapshot& track) {
    if (track.stringCount <= 0) return;
    const int stringSpacing = 30;
    const int totalSlots = song.measureCount * song.slotsPerBar;
    const int rightX = kLeftMargin + totalSlots * kSlotWidth;
    const int bottomY = kTopMargin + (track.stringCount - 1) * stringSpacing;

    // 左侧弦名提示 (stringIdx=0 为最顶上第1弦)
    static const char* kGuitarNames[6] = {"1e", "2B", "3G", "4D", "5A", "6E"};
    static const char* kBassNames[4]   = {"1G", "2D", "3A", "4E"};
    painter.setPen(QColor(90, 90, 90));
    for (int s = 0; s < track.stringCount; ++s) {
        const int y = kTopMargin + s * stringSpacing;
        const char* label = (track.stringCount == 4) ? kBassNames[s % 4] : kGuitarNames[s % 6];
        painter.drawText(24, y + 5, QString::fromUtf8(label));
        painter.setPen(QPen(QColor(130, 130, 130), 1));
        painter.drawLine(kLeftMargin, y, rightX, y);
    }

    // 小节线与步进槽竖线
    for (int globalSlot = 0; globalSlot <= totalSlots; ++globalSlot) {
        const int x = kLeftMargin + globalSlot * kSlotWidth;
        if (globalSlot % song.slotsPerBar == 0) {
            painter.setPen(QPen(QColor(40, 40, 40), 2));
            painter.drawLine(x, kTopMargin, x, bottomY);
            if (globalSlot < totalSlots) {
                painter.drawText(x + 4, kTopMargin - 12,
                                 QStringLiteral("Bar %1").arg(globalSlot / song.slotsPerBar + 1));
            }
        } else if (globalSlot % 4 == 0) {
            painter.setPen(QPen(QColor(185, 185, 185), 1, Qt::DashLine));
            painter.drawLine(x, kTopMargin, x, bottomY);
        } else {
            painter.setPen(QPen(QColor(228, 228, 228), 1));
            painter.drawLine(x, kTopMargin, x, bottomY);
        }
    }

    // 高亮当前光标格
    const int curGlobalSlot = cursorMeasure_ * song.slotsPerBar + cursorSlot_;
    const int curX = kLeftMargin + curGlobalSlot * kSlotWidth;
    const int curY = kTopMargin + std::min(cursorString_, track.stringCount - 1) * stringSpacing;
    painter.setPen(QPen(QColor(30, 120, 230), 2));
    painter.setBrush(QColor(30, 120, 230, 35));
    painter.drawRect(curX + 2, curY - 12, kSlotWidth - 4, 24);
    painter.setBrush(Qt::NoBrush);

    // 绘制音符品位、持续横条与技巧标记
    for (int m = 0; m < static_cast<int>(track.stringMeasures.size()); ++m) {
        const auto& meas = track.stringMeasures[static_cast<size_t>(m)];
        for (int s = 0; s < static_cast<int>(meas.notes.size()); ++s) {
            const int y = kTopMargin + s * stringSpacing;
            for (int sl = 0; sl < static_cast<int>(meas.notes[static_cast<size_t>(s)].size()); ++sl) {
                const auto& note = meas.notes[static_cast<size_t>(s)][static_cast<size_t>(sl)];
                if (note.fret < 0) continue;
                const int x = kLeftMargin + (m * song.slotsPerBar + sl) * kSlotWidth;

                // 持续时值横条
                if (note.durationSteps > 1) {
                    painter.setPen(QPen(QColor(70, 140, 210, 140), 3));
                    painter.drawLine(x + 18, y + 8, x + note.durationSteps * kSlotWidth - 4, y + 8);
                }

                // 白底擦除谱线后写品位数字
                painter.fillRect(x + 4, y - 9, 20, 18, QColor(250, 250, 248));
                painter.setPen(QColor(20, 20, 20));
                QString txt = QString::number(note.fret);
                if (note.articulation == Articulation::Slide) txt = QStringLiteral("/") + txt;
                painter.drawText(QRect(x + 2, y - 10, 24, 20), Qt::AlignCenter, txt);

                if (note.articulation == Articulation::PalmMute ||
                    note.articulation == Articulation::LetRing) {
                    painter.setPen(QColor(160, 80, 20));
                    painter.drawText(x + 4, y - 12,
                                     note.articulation == Articulation::PalmMute
                                         ? QStringLiteral("PM")
                                         : QStringLiteral("LR"));
                }
            }
        }
    }
}

void TabCanvasWidget::mousePressEvent(QMouseEvent* event) {
    setFocus();
    auto snap = facade_.getSnapshot();
    if (!snap || trackIdx_ >= static_cast<int>(snap->tracks.size())) return;
    const auto& track = snap->tracks[static_cast<size_t>(trackIdx_)];
    if (track.stringCount <= 0) return;

    const int globalSlot = (event->pos().x() - kLeftMargin) / kSlotWidth;
    const int totalSlots = snap->measureCount * snap->slotsPerBar;
    if (globalSlot < 0 || globalSlot >= totalSlots) return;

    const int sIdx = std::clamp(
        static_cast<int>(std::round((event->pos().y() - kTopMargin) / 30.0)),
        0, track.stringCount - 1);

    cursorMeasure_ = globalSlot / snap->slotsPerBar;
    cursorSlot_ = globalSlot % snap->slotsPerBar;
    cursorString_ = sIdx;
    resetFretCombo();
    update();
}

void TabCanvasWidget::keyPressEvent(QKeyEvent* event) {
    auto snap = facade_.getSnapshot();
    if (!snap || trackIdx_ >= static_cast<int>(snap->tracks.size())) return;
    const auto& track = snap->tracks[static_cast<size_t>(trackIdx_)];
    if (track.stringCount <= 0) return;

    const int key = event->key();
    if (key >= Qt::Key_0 && key <= Qt::Key_9) {
        // 400ms 双位数品位(10~24)连输状态机
        const int digit = key - Qt::Key_0;
        int fret = digit;
        const bool sameCell = (pendingMeasure_ == cursorMeasure_ &&
                               pendingSlot_ == cursorSlot_ &&
                               pendingString_ == cursorString_);
        if (fretComboTimer_->isActive() && pendingFretDigit_ >= 0 && sameCell) {
            const int combined = pendingFretDigit_ * 10 + digit;
            if (combined <= 24) {
                fret = combined;
                resetFretCombo(); // 合并成两位数后结束本轮连输
            } else {
                // 组合值超过 24 品：覆盖为新个位数并重新计时
                pendingFretDigit_ = digit;
                fretComboTimer_->start();
            }
        } else {
            pendingFretDigit_ = digit;
            pendingMeasure_ = cursorMeasure_;
            pendingSlot_ = cursorSlot_;
            pendingString_ = cursorString_;
            fretComboTimer_->start();
        }
        const int dur = toolBar_ ? toolBar_->selectedDurationSteps() : 4;
        const Articulation art = toolBar_ ? toolBar_->selectedArticulation() : Articulation::Normal;
        facade_.setStringNote(trackIdx_, cursorMeasure_, cursorSlot_, cursorString_, fret, dur, art);
        facade_.previewStringNote(trackIdx_, cursorString_, fret, art);
        return;
    }
    if (key == Qt::Key_Delete || key == Qt::Key_Backspace) {
        deleteSelectedNote();
        return;
    }
    if (key == Qt::Key_Up) {
        resetFretCombo();
        cursorString_ = std::max(0, cursorString_ - 1);
        update();
    } else if (key == Qt::Key_Down) {
        resetFretCombo();
        cursorString_ = std::min(track.stringCount - 1, cursorString_ + 1);
        update();
    } else if (key == Qt::Key_Left) {
        resetFretCombo();
        int g = cursorMeasure_ * snap->slotsPerBar + cursorSlot_;
        g = std::max(0, g - 1);
        cursorMeasure_ = g / snap->slotsPerBar;
        cursorSlot_ = g % snap->slotsPerBar;
        update();
    } else if (key == Qt::Key_Right) {
        resetFretCombo();
        int g = cursorMeasure_ * snap->slotsPerBar + cursorSlot_;
        g = std::min(snap->measureCount * snap->slotsPerBar - 1, g + 1);
        cursorMeasure_ = g / snap->slotsPerBar;
        cursorSlot_ = g % snap->slotsPerBar;
        update();
    } else {
        QWidget::keyPressEvent(event);
    }
}

// ============================================================================
// DrumStaffCanvasWidget: 正统 5 线爵士鼓谱画布
// ============================================================================
DrumStaffCanvasWidget::DrumStaffCanvasWidget(TabGrooveFacade& facade, DrumToolBarWidget* toolBar, QWidget* parent)
    : ScoreCanvasWidget(facade, parent), toolBar_(toolBar) {}

void DrumStaffCanvasWidget::paintScore(QPainter& painter, const SongSnapshot& song, const TrackSnapshot& track) {
    const int totalSlots = song.measureCount * song.slotsPerBar;
    const int rightX = kLeftMargin + totalSlots * kSlotWidth;

    // 左侧鼓件文字引导标
    struct GuideRow { int step; const char* name; };
    static const GuideRow kGuides[] = {
        {0, "Crash"}, {1, "Hi-Hat"}, {2, "Ride"},
        {3, "Hi-Tom"}, {5, "Snare"}, {7, "Fl-Tom"}, {9, "Kick"}
    };
    painter.setPen(QColor(110, 110, 110));
    for (const auto& g : kGuides) {
        const int y = kTopMargin + g.step * kHalfStepPx;
        painter.drawText(12, y + 4, QString::fromUtf8(g.name));
    }

    // 5 条黑色五线谱线固定在 step = 2, 4, 6, 8, 10
    painter.setPen(QPen(QColor(60, 60, 60), 1));
    for (int step : {2, 4, 6, 8, 10}) {
        const int y = kTopMargin + step * kHalfStepPx;
        painter.drawLine(kLeftMargin, y, rightX, y);
    }

    const int topLineY = kTopMargin + 2 * kHalfStepPx;
    const int botLineY = kTopMargin + 10 * kHalfStepPx;
    for (int globalSlot = 0; globalSlot <= totalSlots; ++globalSlot) {
        const int x = kLeftMargin + globalSlot * kSlotWidth;
        if (globalSlot % song.slotsPerBar == 0) {
            painter.setPen(QPen(QColor(35, 35, 35), 2));
            painter.drawLine(x, topLineY, x, botLineY);
            if (globalSlot < totalSlots) {
                painter.drawText(x + 4, kTopMargin - 14,
                                 QStringLiteral("Bar %1").arg(globalSlot / song.slotsPerBar + 1));
            }
        } else if (globalSlot % 4 == 0) {
            painter.setPen(QPen(QColor(185, 185, 185), 1, Qt::DashLine));
            painter.drawLine(x, kTopMargin, x, botLineY);
        } else {
            painter.setPen(QPen(QColor(232, 232, 232), 1));
            painter.drawLine(x, kTopMargin, x, botLineY);
        }
    }

    // 高亮当前选中列（便于定位当前编辑小节与槽位）
    const int curGlobalSlot = cursorMeasure_ * song.slotsPerBar + cursorSlot_;
    if (curGlobalSlot >= 0 && curGlobalSlot < totalSlots) {
        const int curX = kLeftMargin + curGlobalSlot * kSlotWidth;
        painter.fillRect(curX, kTopMargin - 8, kSlotWidth, botLineY - kTopMargin + 16,
                         QColor(30, 120, 230, 26));
    }

    // 绘制鼓点符头（鼓类 ●，镲片 × / 开镲 ⊗）与简易同列符干
    for (int m = 0; m < static_cast<int>(track.drumMeasures.size()); ++m) {
        const auto& meas = track.drumMeasures[static_cast<size_t>(m)];
        for (int sl = 0; sl < static_cast<int>(meas.slotHits.size()); ++sl) {
            const auto& hits = meas.slotHits[static_cast<size_t>(sl)];
            if (hits.empty()) continue;

            const int cx = kLeftMargin + (m * song.slotsPerBar + sl) * kSlotWidth + kSlotWidth / 2;
            int minY = 9999;
            int maxY = 0;
            for (const auto& h : hits) {
                const int step = drumPieceStaffStep(h.piece);
                const int cy = kTopMargin + step * kHalfStepPx;
                minY = std::min(minY, cy);
                maxY = std::max(maxY, cy);

                const bool isCymbal = (h.piece == DrumPiece::Crash ||
                                       h.piece == DrumPiece::ClosedHiHat ||
                                       h.piece == DrumPiece::OpenHiHat ||
                                       h.piece == DrumPiece::Ride);
                const int r = (h.velocity == VelocityLevel::Ghost) ? 4 : 6;
                painter.setPen(QPen(QColor(25, 25, 25), 2));

                if (h.piece == DrumPiece::Crash) {
                    // 上加一线短横线
                    painter.drawLine(cx - 9, cy, cx + 9, cy);
                }
                if (isCymbal) {
                    painter.drawLine(cx - r, cy - r, cx + r, cy + r);
                    painter.drawLine(cx - r, cy + r, cx + r, cy - r);
                    if (h.piece == DrumPiece::OpenHiHat) {
                        painter.setBrush(Qt::NoBrush);
                        painter.drawEllipse(QPoint(cx, cy), r + 2, r + 2);
                    }
                } else {
                    painter.setBrush(QColor(30, 30, 30));
                    painter.drawEllipse(QPoint(cx, cy), r + 1, r - 1);
                }

                if (h.velocity == VelocityLevel::Accent) {
                    painter.drawText(cx - 4, cy - 9, QStringLiteral(">"));
                } else if (h.velocity == VelocityLevel::Ghost) {
                    painter.setPen(QColor(95, 95, 95));
                    painter.drawText(cx - 12, cy + 4, QStringLiteral("("));
                    painter.drawText(cx + 8,  cy + 4, QStringLiteral(")"));
                }
            }
            if (maxY > minY) {
                painter.setPen(QPen(QColor(80, 80, 80), 1));
                painter.drawLine(cx + 6, minY, cx + 6, maxY);
            }
        }
    }
}

void DrumStaffCanvasWidget::mousePressEvent(QMouseEvent* event) {
    setFocus();
    auto snap = facade_.getSnapshot();
    if (!snap || trackIdx_ >= static_cast<int>(snap->tracks.size())) return;

    const int globalSlot = (event->pos().x() - kLeftMargin) / kSlotWidth;
    const int totalSlots = snap->measureCount * snap->slotsPerBar;
    if (globalSlot < 0 || globalSlot >= totalSlots) return;

    const int mIdx = globalSlot / snap->slotsPerBar;
    const int sIdx = globalSlot % snap->slotsPerBar;
    cursorMeasure_ = mIdx;
    cursorSlot_ = sIdx;

    // 吸附最近的合法鼓件 step 坐标: {0, 1, 2, 3, 5, 7, 9}
    static const int kValidSteps[] = {0, 1, 2, 3, 5, 7, 9};
    int bestStep = 9;
    int bestDist = 9999;
    for (int st : kValidSteps) {
        const int y = kTopMargin + st * kHalfStepPx;
        const int d = std::abs(event->pos().y() - y);
        if (d < bestDist) {
            bestDist = d;
            bestStep = st;
        }
    }
    if (bestDist > 16) return;

    DrumPiece piece = DrumPiece::Kick;
    switch (bestStep) {
        case 0: piece = DrumPiece::Crash; break;
        case 1: piece = (toolBar_ && toolBar_->isOpenHiHatMode())
                            ? DrumPiece::OpenHiHat : DrumPiece::ClosedHiHat; break;
        case 2: piece = DrumPiece::Ride; break;
        case 3: piece = DrumPiece::HighTom; break;
        case 5: piece = DrumPiece::Snare; break;
        case 7: piece = DrumPiece::FloorTom; break;
        default: piece = DrumPiece::Kick; break;
    }

    const auto& hits = snap->tracks[static_cast<size_t>(trackIdx_)]
                           .drumMeasures[static_cast<size_t>(mIdx)]
                           .slotHits[static_cast<size_t>(sIdx)];

    auto it = std::find_if(hits.begin(), hits.end(), [&](const DrumHitData& h) {
        if (bestStep == 1) {
            return h.piece == DrumPiece::ClosedHiHat || h.piece == DrumPiece::OpenHiHat;
        }
        return h.piece == piece;
    });

    if (event->button() == Qt::LeftButton) {
        if (it != hits.end()) {
            facade_.clearDrumHit(trackIdx_, mIdx, sIdx, it->piece);
        } else {
            const VelocityLevel vel = toolBar_ ? toolBar_->selectedVelocity() : VelocityLevel::Normal;
            facade_.setDrumHit(trackIdx_, mIdx, sIdx, piece, vel);
            facade_.previewDrumHit(piece, vel);
        }
    } else if (event->button() == Qt::RightButton && it != hits.end()) {
        // 右键循环切换三档力度: Normal -> Accent -> Ghost
        VelocityLevel nextVel = VelocityLevel::Normal;
        if (it->velocity == VelocityLevel::Normal) nextVel = VelocityLevel::Accent;
        else if (it->velocity == VelocityLevel::Accent) nextVel = VelocityLevel::Ghost;
        facade_.setDrumHit(trackIdx_, mIdx, sIdx, it->piece, nextVel);
    }
}

} // namespace tabgroove
