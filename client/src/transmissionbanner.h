#pragma once

#include <QString>
#include <QStringList>
#include <QWidget>

class QLabel;

// Tarja no topo do monitor principal, acima das outras janelas, com o canal e
// quem está transmitindo. Não recebe o foco nem cliques, que passam para a
// janela de baixo. Deve ser criada sem janela pai, para aparecer mesmo com o
// painel oculto na bandeja.
class TransmissionBanner : public QWidget
{
    Q_OBJECT

public:
    explicit TransmissionBanner(const QColor& color);

    // Mostra a tarja ou atualiza o texto. Use hide() para ocultá-la.
    void showTransmission(const QString& channel, const QStringList& speakers);

private:
    QLabel* label_;
};
