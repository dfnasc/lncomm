#pragma once

#include "keyboardstate.h"

#include <QPushButton>
#include <QTimer>

// Botão que exibe uma combinação e, ao ser clicado, grava uma nova.
// A gravação termina quando uma das teclas é solta; Esc cancela.
class HotkeyEdit : public QPushButton
{
    Q_OBJECT

public:
    explicit HotkeyEdit(QWidget* parent = nullptr);

    HotkeyCombo combo() const { return combo_; }
    void setCombo(const HotkeyCombo& combo);

signals:
    void recordingChanged(bool recording);
    // A combinação só passa a valer se quem recebe chamar setCombo().
    void comboRecorded(const HotkeyCombo& combo);

protected:
    bool event(QEvent* event) override;
    void focusOutEvent(QFocusEvent* event) override;
    void hideEvent(QHideEvent* event) override;

private:
    void startRecording();
    void stopRecording();
    void poll();
    void updateText();
    QString describe(const HotkeyCombo& combo) const;

    std::unique_ptr<KeyboardState> keyboard_;
    QTimer timer_;
    HotkeyCombo combo_;
    HotkeyCombo recorded_;
    bool recording_ = false;
    bool waitForRelease_ = false;
};
