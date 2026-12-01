#pragma once

#include "overlaywindow.h"

#include <QStringList>
#include <QTimer>

class QListWidget;

// Janela quadrada, no centro do monitor principal, com a lista de canais e o
// canal atual em destaque. Aparece durante a troca de canal pelos atalhos e some
// sozinha pouco depois da última troca.
class ChannelPicker : public OverlayWindow
{
    Q_OBJECT

public:
    explicit ChannelPicker(const QColor& highlight);

    void showChannels(const QStringList& channels, int current);

private:
    QListWidget* list_;
    QTimer hideTimer_;
};
