#pragma once

#include "overlaywindow.h"

#include <QString>

class QLabel;

// Tarja no topo do monitor principal, com o canal e quem está transmitindo.
class TransmissionBanner : public OverlayWindow
{
    Q_OBJECT

public:
    TransmissionBanner();

    // Mostra a tarja ou atualiza o conteúdo. Use hide() para ocultá-la.
    void showMessage(const QColor& color, const QString& channel, const QString& message);

private:
    QLabel* label_;
};
