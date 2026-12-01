#include "transmissionbanner.h"

#include <QGuiApplication>
#include <QLabel>
#include <QPalette>
#include <QScreen>
#include <QVBoxLayout>

namespace {

constexpr int kHorizontalMargin = 16;
constexpr int kVerticalMargin = 8;
constexpr qreal kFontScale = 1.6;

} // namespace

TransmissionBanner::TransmissionBanner(const QColor& color)
    : QWidget(nullptr,
              Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint
                  | Qt::WindowDoesNotAcceptFocus | Qt::WindowTransparentForInput)
    , label_(new QLabel)
{
    setAttribute(Qt::WA_ShowWithoutActivating);
    setFocusPolicy(Qt::NoFocus);

    QPalette colors = palette();
    colors.setColor(QPalette::Window, color);
    colors.setColor(QPalette::WindowText, Qt::white);
    setPalette(colors);
    setAutoFillBackground(true);

    QFont font = label_->font();
    font.setPointSizeF(font.pointSizeF() * kFontScale);
    font.setBold(true);
    label_->setFont(font);
    label_->setPalette(colors);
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

void TransmissionBanner::showTransmission(const QString& channel, const QStringList& speakers)
{
    const QScreen* screen = QGuiApplication::primaryScreen();
    if (!screen)
        return;

    // A área disponível exclui a barra de tarefas, que pode estar no topo.
    const QRect area = screen->availableGeometry();
    const QString text =
        QStringLiteral("%1 • %2").arg(channel, speakers.join(QStringLiteral(", ")));
    label_->setText(label_->fontMetrics().elidedText(text.simplified(), Qt::ElideRight,
                                                     area.width() - 2 * kHorizontalMargin));
    setGeometry(area.x(), area.y(), area.width(), sizeHint().height());

    if (!isVisible()) {
        show();
        raise(); // fica acima também de outras janelas "sempre visíveis"
    }
}
