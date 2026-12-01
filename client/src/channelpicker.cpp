#include "channelpicker.h"

#include <QLabel>
#include <QListWidget>
#include <QVBoxLayout>

namespace {

const QColor kBackground(0x20, 0x21, 0x24);

constexpr int kSide = 340;
constexpr int kMargin = 16;
constexpr int kItemPadding = 10;
constexpr int kTextWidth = kSide - 2 * kMargin - 2 * kItemPadding - 8; // com folga
constexpr int kHideDelayMs = 2000;
constexpr qreal kFontScale = 1.4;

} // namespace

ChannelPicker::ChannelPicker(const QColor& highlight)
    : list_(new QListWidget)
{
    setFixedSize(kSide, kSide);
    setColors(kBackground, Qt::white);

    QFont font = this->font();
    font.setPointSizeF(font.pointSizeF() * kFontScale);

    auto* title = new QLabel(tr("Canais"));
    QFont titleFont = font;
    titleFont.setBold(true);
    title->setFont(titleFont);
    title->setAlignment(Qt::AlignCenter);

    list_->setFont(font);
    list_->setFrameShape(QFrame::NoFrame);
    list_->setFocusPolicy(Qt::NoFocus);
    list_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    list_->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    // As cores são fixas para não dependerem do tema nem de a janela estar ativa.
    list_->setStyleSheet(
        QStringLiteral("QListWidget { background: %1; color: white; }"
                       "QListWidget::item { padding: 6px %3px; border: none; color: white; }"
                       "QListWidget::item:selected { background: %2; color: white; }")
            .arg(kBackground.name(), highlight.name())
            .arg(kItemPadding));

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(kMargin, kMargin, kMargin, kMargin);
    layout->addWidget(title);
    layout->addWidget(list_, 1);

    hideTimer_.setSingleShot(true);
    hideTimer_.setInterval(kHideDelayMs);
    connect(&hideTimer_, &QTimer::timeout, this, &QWidget::hide);
}

void ChannelPicker::showChannels(const QStringList& channels, int current)
{
    list_->clear();
    // Nomes longos são abreviados aqui porque a lista alargaria a linha em vez de
    // abreviá-los.
    for (const QString& channel : channels)
        list_->addItem(list_->fontMetrics().elidedText(channel, Qt::ElideRight, kTextWidth));
    list_->setCurrentRow(current);

    const QRect area = screenArea();
    move(area.x() + (area.width() - width()) / 2, area.y() + (area.height() - height()) / 2);
    showOnTop();
    // Depois de exibir a janela, quando a lista já tem seu tamanho final.
    if (const QListWidgetItem* item = list_->currentItem())
        list_->scrollToItem(item, QAbstractItemView::PositionAtCenter);
    hideTimer_.start();
}
