#pragma once
#include "TabGrooveFacade.h"
#include "ui/UiPreferences.h"

#include <QMainWindow>
class QComboBox;
class QLabel;
class QListWidget;
class QPushButton;
class QScrollArea;
class QSpinBox;
class QStackedWidget;
class QTimer;

namespace tabgroove {

class StringToolBarWidget;
class DrumToolBarWidget;
class TabCanvasWidget;
class DrumStaffCanvasWidget;

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(TabGrooveFacade& facade, QWidget* parent = nullptr);

private:
    void rebuildUiFromSnapshot();
    void onSelectedTrackChanged(int row);
    void onPlayheadTick();

    TabGrooveFacade& facade_;
    UiPreferences prefs_;
    int selectedTrackIdx_ = 0;

    QPushButton* undoBtn_ = nullptr;
    QPushButton* redoBtn_ = nullptr;
    QPushButton* playBtn_ = nullptr;
    QSpinBox* bpmSpin_ = nullptr;
    QComboBox* timeSigBox_ = nullptr;
    QPushButton* metronomeBtn_ = nullptr;
    QPushButton* delBarBtn_ = nullptr;
    QLabel* positionLabel_ = nullptr;

    QListWidget* trackList_ = nullptr;
    QStackedWidget* toolBarStack_ = nullptr;
    StringToolBarWidget* stringToolBar_ = nullptr;
    DrumToolBarWidget* drumToolBar_ = nullptr;

    QScrollArea* canvasScroll_ = nullptr;
    TabCanvasWidget* tabCanvas_ = nullptr;
    DrumStaffCanvasWidget* drumCanvas_ = nullptr;

    QTimer* playheadTimer_ = nullptr;
};

} // namespace tabgroove
