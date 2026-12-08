#include "ui/TrackToolBar.h"

#include <QComboBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>

namespace tabgroove {

TrackToolBarWidget::TrackToolBarWidget(QWidget* parent) : QWidget(parent) {}

StringToolBarWidget::StringToolBarWidget(QWidget* parent) : TrackToolBarWidget(parent) {
    auto* layout = new QHBoxLayout(this);
    layout->setContentsMargins(8, 4, 8, 4);

    layout->addWidget(new QLabel(QStringLiteral("音符时值:"), this));
    auto* durBox = new QComboBox(this);
    durBox->addItem(QStringLiteral("全音符 (16格)"), 16);
    durBox->addItem(QStringLiteral("二分音符 (8格)"), 8);
    durBox->addItem(QStringLiteral("四分音符 (4格)"), 4);
    durBox->addItem(QStringLiteral("八分音符 (2格)"), 2);
    durBox->addItem(QStringLiteral("十六分音符 (1格)"), 1);
    durBox->setCurrentIndex(2);
    connect(durBox, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this, durBox](int idx) {
        durationSteps_ = durBox->itemData(idx).toInt();
    });
    layout->addWidget(durBox);

    layout->addWidget(new QLabel(QStringLiteral("演奏技巧:"), this));
    auto* techBox = new QComboBox(this);
    techBox->addItem(QStringLiteral("普通 (Normal)"), static_cast<int>(Articulation::Normal));
    techBox->addItem(QStringLiteral("闷音 (PM)"), static_cast<int>(Articulation::PalmMute));
    techBox->addItem(QStringLiteral("延音 (LR)"), static_cast<int>(Articulation::LetRing));
    techBox->addItem(QStringLiteral("滑音 (/ Slide)"), static_cast<int>(Articulation::Slide));
    connect(techBox, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this, techBox](int idx) {
        articulation_ = static_cast<Articulation>(techBox->itemData(idx).toInt());
    });
    layout->addWidget(techBox);

    auto* delBtn = new QPushButton(QStringLiteral("删除选中音符 (Del)"), this);
    connect(delBtn, &QPushButton::clicked, this, &StringToolBarWidget::deleteSelectedNoteRequested);
    layout->addWidget(delBtn);
    layout->addStretch();
}

void StringToolBarWidget::resetToolState() {
    durationSteps_ = 4;
    articulation_ = Articulation::Normal;
}

DrumToolBarWidget::DrumToolBarWidget(QWidget* parent) : TrackToolBarWidget(parent) {
    auto* layout = new QHBoxLayout(this);
    layout->setContentsMargins(8, 4, 8, 4);

    layout->addWidget(new QLabel(QStringLiteral("默认力度:"), this));
    auto* velBox = new QComboBox(this);
    velBox->addItem(QStringLiteral("普通 (Normal)"), static_cast<int>(VelocityLevel::Normal));
    velBox->addItem(QStringLiteral("重音 (Accent >)"), static_cast<int>(VelocityLevel::Accent));
    velBox->addItem(QStringLiteral("轻音 (Ghost)"), static_cast<int>(VelocityLevel::Ghost));
    connect(velBox, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this, velBox](int idx) {
        velocity_ = static_cast<VelocityLevel>(velBox->itemData(idx).toInt());
    });
    layout->addWidget(velBox);

    auto* hhBtn = new QPushButton(QStringLiteral("踩镲模式: 闭镲 ×"), this);
    hhBtn->setCheckable(true);
    connect(hhBtn, &QPushButton::toggled, this, [this, hhBtn](bool checked) {
        openHiHatMode_ = checked;
        hhBtn->setText(checked ? QStringLiteral("踩镲模式: 开镲 ⊗")
                               : QStringLiteral("踩镲模式: 闭镲 ×"));
    });
    layout->addWidget(hhBtn);

    auto* clearBtn = new QPushButton(QStringLiteral("清空当前小节鼓点"), this);
    connect(clearBtn, &QPushButton::clicked, this, &DrumToolBarWidget::clearCurrentMeasureRequested);
    layout->addWidget(clearBtn);
    layout->addStretch();
}

void DrumToolBarWidget::resetToolState() {
    velocity_ = VelocityLevel::Normal;
    openHiHatMode_ = false;
}

} // namespace tabgroove
