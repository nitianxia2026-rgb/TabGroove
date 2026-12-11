#include "ui/TrackSidebar.h"

#include <QGridLayout>  // 2x2 网格托盘
#include <QHBoxLayout>  // 水平托盘
#include <QLabel>       // 纯文字标签
#include <QMouseEvent>  // 鼠标点击事件
#include <QPushButton>  // 按钮
#include <QScrollArea>  // 滚动容器
#include <QSlider>      // 音量滑块
#include <QVBoxLayout>  // 竖直托盘
#include <cmath>        // std::lround 四舍五入

namespace tabgroove {

// 匿名命名空间：里面的小工具函数只在本文件内部使用，不对外暴露
namespace {

// 小工具 1：把乐器枚举翻译成中文标签
QString kindTagText(InstrumentKind kind) {
    switch (kind) {
    case InstrumentKind::AcousticGuitar: return QStringLiteral("木吉他 6弦");
    case InstrumentKind::ElectricGuitar: return QStringLiteral("电吉他 6弦");
    case InstrumentKind::ElectricBass:   return QStringLiteral("电贝斯 4弦");
    case InstrumentKind::DrumKit:        return QStringLiteral("爵士鼓 5线");
    }
    return QStringLiteral("轨道");
}

// 小工具 2：专门造带“按下变色亮灯”效果的小开关按钮（给 M/S/OD/DLY/LPF 复用，省得写 5 遍样式！）
QPushButton* makeToggleChip(const QString& text, const QString& activeColor, QWidget* parent) {
    auto* btn = new QPushButton(text, parent);
    btn->setCheckable(true); // 设为电灯开关（按一下保持亮灯）
    btn->setFixedHeight(24);
    // QSS 样式表（类似网页 CSS）：没按下是浅灰色，按下(:checked)变成 activeColor 亮色！
    btn->setStyleSheet(QStringLiteral(
                           "QPushButton { border: 1px solid #c5cad3; border-radius: 4px; background: #f5f7fa; color: #333; font-size: 11px; font-weight: 600; padding: 0 5px; }"
                           "QPushButton:checked { background: %1; border-color: %1; color: #ffffff; }"
                           ).arg(activeColor));
    return btn;
}

} // namespace

// ============================================================================
// 1. TrackCardWidget 构造函数：把单张卡片的 3 排零件拼起来 + 接上对讲机信号
// ============================================================================
TrackCardWidget::TrackCardWidget(int trackIdx, QWidget* parent)
    : QWidget(parent), trackIdx_(trackIdx) {
    setObjectName(QStringLiteral("TrackCard"));       // 给卡片起个样式名字，方便后面单独画边框
    setAttribute(Qt::WA_StyledBackground, true);      // 允许自定义背景色和圆角边框生效

    auto* root = new QVBoxLayout(this);               // 卡片内部最外层是竖直托盘（放 3 排）
    root->setContentsMargins(10, 8, 10, 8);
    root->setSpacing(6);

    // --- 第 1 排：轨道名 + 右上角 × 删除按钮 ---
    auto* headRow = new QHBoxLayout();
    titleLabel_ = new QLabel(this);
    titleLabel_->setStyleSheet(QStringLiteral("font-weight: 600; font-size: 12px; color: #1f2430;"));
    deleteBtn_ = new QPushButton(QStringLiteral("×"), this);
    deleteBtn_->setFixedSize(22, 22);
    headRow->addWidget(titleLabel_, 1); // 1 表示把多余宽度都给标题
    headRow->addWidget(deleteBtn_);
    root->addLayout(headRow);

    // --- 第 2 排：M 静音 + S 独奏 + 音量滑块 + 百分比文字 ---
    auto* mixRow = new QHBoxLayout();
    muteBtn_ = makeToggleChip(QStringLiteral("M"), QStringLiteral("#d94848"), this); // 静音亮红灯
    muteBtn_->setFixedWidth(28);
    soloBtn_ = makeToggleChip(QStringLiteral("S"), QStringLiteral("#d9822b"), this); // 独奏亮橙灯
    soloBtn_->setFixedWidth(28);

    volumeSlider_ = new QSlider(Qt::Horizontal, this); // 水平左右拖动的滑块
    volumeSlider_->setRange(0, 100);                   // 范围 0% ~ 100%
    volumeSlider_->setValue(80);                       // 默认 80%

    volumeLabel_ = new QLabel(QStringLiteral("80%"), this);
    volumeLabel_->setFixedWidth(34);

    mixRow->addWidget(muteBtn_);
    mixRow->addWidget(soloBtn_);
    mixRow->addWidget(volumeSlider_, 1);
    mixRow->addWidget(volumeLabel_);
    root->addLayout(mixRow);

    // --- 第 3 排：OD / DLY / LPF 三个效果器开关 ---
    auto* fxRow = new QHBoxLayout();
    odBtn_  = makeToggleChip(QStringLiteral("OD 失真"),  QStringLiteral("#c2410c"), this);
    dlyBtn_ = makeToggleChip(QStringLiteral("DLY 延迟"), QStringLiteral("#2563eb"), this);
    lpfBtn_ = makeToggleChip(QStringLiteral("LPF 低通"), QStringLiteral("#0d9488"), this);
    fxRow->addWidget(odBtn_, 1);
    fxRow->addWidget(dlyBtn_, 1);
    fxRow->addWidget(lpfBtn_, 1);
    root->addLayout(fxRow);

    // --- 接上对讲机：点按钮/拖滑块时，用 emit 往外广播给 TrackSidebar ---
    connect(deleteBtn_, &QPushButton::clicked, this, [this]() { emit deleteRequested(trackIdx_); });
    connect(volumeSlider_, &QSlider::valueChanged, this, [this](int val) {
        volumeLabel_->setText(QStringLiteral("%1%").arg(val));
        emit volumeChanged(trackIdx_, static_cast<float>(val) / 100.0f); // 0..100 转成 0.0..1.0
    });
    connect(muteBtn_, &QPushButton::toggled, this, [this](bool on) { emit muteToggled(trackIdx_, on); });
    connect(soloBtn_, &QPushButton::toggled, this, [this](bool on) { emit soloToggled(trackIdx_, on); });
    connect(odBtn_,   &QPushButton::toggled, this, [this](bool on) { emit effectToggled(trackIdx_, EffectKind::Overdrive, on); });
    connect(dlyBtn_,  &QPushButton::toggled, this, [this](bool on) { emit effectToggled(trackIdx_, EffectKind::Delay, on); });
    connect(lpfBtn_,  &QPushButton::toggled, this, [this](bool on) { emit effectToggled(trackIdx_, EffectKind::LowPass, on); });
}

// ============================================================================
// 2. 照着最新快照原地刷新这张卡片的外观
// ============================================================================
void TrackCardWidget::updateFromSnapshot(int trackIdx, const TrackSnapshot& track, bool selected, bool canDelete) {
    trackIdx_ = trackIdx;
    kind_ = track.kind;

    // 选中的轨道前面加个 "▶ " 箭头
    const QString prefix = selected ? QStringLiteral("▶ ") : QStringLiteral("   ");
    titleLabel_->setText(QStringLiteral("%1%2. %3 [%4]")
                             .arg(prefix)
                             .arg(trackIdx + 1)
                             .arg(QString::fromUtf8(track.name.c_str()))
                             .arg(kindTagText(track.kind)));
    deleteBtn_->setEnabled(canDelete); // 只剩 1 条轨时变灰

    // 关键防坑：如果鼠标正按着滑块拖动(!isSliderDown)，不要强行抢走滑块位置！
    const int volPercent = static_cast<int>(std::lround(track.volume * 100.0f));
    if (!volumeSlider_->isSliderDown()) {
        volumeSlider_->blockSignals(true);
        volumeSlider_->setValue(volPercent);
        volumeSlider_->blockSignals(false);
        volumeLabel_->setText(QStringLiteral("%1%").arg(volPercent));
    }

    // 写个小 Lambda 统一同步 5 个开关按钮（三明治写法防死循环）
    auto syncBtn = [](QPushButton* btn, bool checked) {
        btn->blockSignals(true);
        btn->setChecked(checked);
        btn->blockSignals(false);
    };
    syncBtn(muteBtn_, track.muted);
    syncBtn(soloBtn_, track.soloed);
    syncBtn(odBtn_,   track.overdriveEnabled);
    syncBtn(dlyBtn_,  track.delayEnabled);
    syncBtn(lpfBtn_,  track.lowPassEnabled);

    // 选中时画亮蓝边框 + 浅蓝底色，未选中画白底灰框
    if (selected) {
        setStyleSheet(QStringLiteral("#TrackCard { background: #eaf2ff; border: 2px solid #2563eb; border-radius: 6px; }"));
    } else {
        setStyleSheet(QStringLiteral("#TrackCard { background: #ffffff; border: 1px solid #d8dde6; border-radius: 6px; }"));
    }
}

// ============================================================================
// 3. 重写鼠标点击事件：点到卡片空白处就喊一声“选中我！”
// ============================================================================
void TrackCardWidget::mousePressEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton) {
        emit selectedRequested(trackIdx_);
    }
    QWidget::mousePressEvent(event); // 把事件继续交给父类 QWidget 正常处理
}
// ============================================================================
// 4. TrackSidebar 构造函数：顶部 2x2 新增按钮 + 下面可滚动的卡片区
// ============================================================================
// ============================================================================
// 4. TrackSidebar 构造函数：顶部 2x2 新增按钮 + 下面可滚动的卡片区
// ============================================================================
TrackSidebar::TrackSidebar(TabGrooveFacade& facade, QWidget* parent)
    : QWidget(parent), facade_(facade) {
    setFixedWidth(268); // 固定左侧面板宽度

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(6);

    auto* headerLabel = new QLabel(QStringLiteral("轨道与混音台"), this);
    headerLabel->setStyleSheet(QStringLiteral("font-weight: 700; font-size: 13px; color: #1d2939;"));
    root->addWidget(headerLabel);

    // 2 行 x 2 列网格托盘：补齐全部 4 类乐器新增按钮！
    auto* addGrid = new QGridLayout();
    addGrid->setSpacing(4);
    auto* addElecGtrBtn = new QPushButton(QStringLiteral("+ 电吉他"), this);
    auto* addAcouGtrBtn = new QPushButton(QStringLiteral("+ 木吉他"), this);
    auto* addBassBtn    = new QPushButton(QStringLiteral("+ 电贝斯"), this);
    auto* addDrumBtn    = new QPushButton(QStringLiteral("+ 爵士鼓"), this);
    addGrid->addWidget(addElecGtrBtn, 0, 0); // 第0行第0列
    addGrid->addWidget(addAcouGtrBtn, 0, 1); // 第0行第1列
    addGrid->addWidget(addBassBtn,    1, 0); // 第1行第0列
    addGrid->addWidget(addDrumBtn,    1, 1); // 第1行第1列
    root->addLayout(addGrid);

    // 下面放一个可上下滚动的卡片容器
    scrollArea_ = new QScrollArea(this);
    scrollArea_->setWidgetResizable(true);
    scrollArea_->setFrameShape(QFrame::NoFrame);
    cardsHost_ = new QWidget(scrollArea_);
    cardsLayout_ = new QVBoxLayout(cardsHost_);
    cardsLayout_->setContentsMargins(0, 2, 4, 2);
    cardsLayout_->setSpacing(8);
    cardsLayout_->addStretch(1); // 底部弹簧：把卡片们都顶在上面排齐
    scrollArea_->setWidget(cardsHost_);
    root->addWidget(scrollArea_, 1);

    // 写个小工具 Lambda 给 4 个新增按钮统一接上电线（省得写 4 遍 connect）
    auto wireAdd = [this](QPushButton* btn, InstrumentKind kind, const char* utf8Name) {
        connect(btn, &QPushButton::clicked, this, [this, kind, utf8Name]() {
            const int idx = facade_.addTrack(kind, utf8Name); // 调队长遥控器加轨
            emit trackAdded(idx);                             // 通知 MainWindow 选中新轨
        });
    };
    wireAdd(addElecGtrBtn, InstrumentKind::ElectricGuitar, "过载电吉他");
    wireAdd(addAcouGtrBtn, InstrumentKind::AcousticGuitar, "民谣木吉他");
    wireAdd(addBassBtn,    InstrumentKind::ElectricBass,   "电贝斯");
    wireAdd(addDrumBtn,    InstrumentKind::DrumKit,        "标准爵士鼓");
}

// ============================================================================
// 5. 同步快照：轨道数没变就“原地刷新”，变了才重建卡片（防拖滑块断触！）
// ============================================================================
void TrackSidebar::syncFromSnapshot(const SongSnapshot& song, int selectedTrackIdx) {
    bool needsRebuild = (cards_.size() != song.tracks.size());
    if (!needsRebuild) {
        for (size_t i = 0; i < song.tracks.size(); ++i) {
            if (cards_[i]->instrumentKind() != song.tracks[i].kind) {
                needsRebuild = true;
                break;
            }
        }
    }
    if (needsRebuild) {
        rebuildCards(song, selectedTrackIdx);
        return;
    }

    const bool canDelete = song.tracks.size() > 1;
    for (int i = 0; i < static_cast<int>(song.tracks.size()); ++i) {
        cards_[static_cast<size_t>(i)]->updateFromSnapshot(
            i, song.tracks[static_cast<size_t>(i)], i == selectedTrackIdx, canDelete);
    }
}

// ============================================================================
// 6. 重建全部卡片，并把每张卡片的 6 个对讲机信号接到队长遥控器上
// ============================================================================
void TrackSidebar::rebuildCards(const SongSnapshot& song, int selectedTrackIdx) {
    for (auto* card : cards_) {
        cardsLayout_->removeWidget(card);
        card->deleteLater(); // Qt 安全删除控件的方式
    }
    cards_.clear();

    const bool canDelete = song.tracks.size() > 1;
    for (int i = 0; i < static_cast<int>(song.tracks.size()); ++i) {
        auto* card = new TrackCardWidget(i, cardsHost_);
        card->updateFromSnapshot(i, song.tracks[static_cast<size_t>(i)], i == selectedTrackIdx, canDelete);

        // 接听这张卡片的 6 个对讲机频道，转发给队长遥控器或主窗口
        connect(card, &TrackCardWidget::selectedRequested, this, &TrackSidebar::trackSelected);
        connect(card, &TrackCardWidget::deleteRequested, this, [this](int idx) { facade_.removeTrack(idx); });
        connect(card, &TrackCardWidget::volumeChanged,   this, [this](int idx, float v) { facade_.setTrackVolume(idx, v); });
        connect(card, &TrackCardWidget::muteToggled,     this, [this](int idx, bool m)  { facade_.setTrackMute(idx, m); });
        connect(card, &TrackCardWidget::soloToggled,     this, [this](int idx, bool s)  { facade_.setTrackSolo(idx, s); });
        connect(card, &TrackCardWidget::effectToggled,   this, [this](int idx, EffectKind fx, bool on) {
            facade_.setTrackEffect(idx, fx, on);
        });

        // 插在底部弹簧之前
        cardsLayout_->insertWidget(cardsLayout_->count() - 1, card);
        cards_.push_back(card); // 存进 STL vector
    }
}
} // namespace tabgroove