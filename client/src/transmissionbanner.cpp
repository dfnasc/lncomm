#include "transmissionbanner.h"

#include <QLabel>
#include <QVBoxLayout>

namespace {

constexpr int kHorizontalMargin = 16;
constexpr int kVerticalMargin = 8;
constexpr qreal kFontScale = 1.6;

} // namespace

TransmissionBanner::TransmissionBanner()
    : label_(new QLabel)
{
    QFont font = label_->font();
    font.setPointSizeF(font.pointSizeF() * kFontScale);
    font.setBold(true);
    label_->setFont(font);
    label_->setAlignment(Qt::AlignCenter);
    // Os nomes vêm da rede e não devem ser interpretados como HTML.
    label_->setTextFormat(Qt::PlainText);
    // O texto não define a largura da tarja, que é sempre a do monitor.
    label_->setMinimumWidth(1);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(kHorizontalMargin, kVerticalMargin, kHorizontalMargin,
                               kVerticalMargin);
    layout->addWidget(label_);
}

void TransmissionBanner::showMessage(const QColor& color, const QString& channel,
                                     const QString& message)
{
    setColors(color, Qt::white);

    const QRect area = screenArea();
    const QString text = QStringLiteral("%1 • %2").arg(channel, message);
    label_->setText(label_->fontMetrics().elidedText(text.simplified(), Qt::ElideRight,
                                                     area.width() - 2 * kHorizontalMargin));
    setGeometry(area.x(), area.y(), area.width(), sizeHint().height());
    showOnTop();
}
