#pragma once

#include <QWidget>

// Base das janelas de aviso: sem bordas e acima das outras janelas. Não recebem
// o foco nem cliques, que passam para a janela de baixo. São criadas sem janela
// pai, para aparecerem mesmo com o painel minimizado ou na bandeja.
class OverlayWindow : public QWidget
{
    Q_OBJECT

protected:
    OverlayWindow();

    void setColors(const QColor& background, const QColor& text);
    // Mostra a janela, sem ativá-la, acima também das outras "sempre visíveis".
    void showOnTop();
    // Área do monitor principal sem a barra de tarefas.
    static QRect screenArea();
};
