#pragma once

#include "keyboardstate.h"

#include <QObject>
#include <QTimer>

// Monitora os atalhos globais. Vive na thread do motor (Engine), para que uma
// pausa na interface não atrase o início ou o fim da transmissão.
class GlobalHotkeys : public QObject
{
    Q_OBJECT

public:
    explicit GlobalHotkeys(QObject* parent = nullptr);

    void start();
    void stop();
    void setHotkeys(const HotkeySet& hotkeys);
    // Desativado enquanto o usuário grava uma nova combinação.
    void setEnabled(bool enabled);

signals:
    void pushToTalkChanged(bool pressed);
    void channelStepPressed(int step); // -1 = canal anterior, 1 = próximo

private:
    void poll();
    void update(bool pushToTalk, bool previousChannel, bool nextChannel);
    bool isComboDown(const HotkeyCombo& combo) const;

    std::unique_ptr<KeyboardState> keyboard_;
    QTimer timer_;
    HotkeySet hotkeys_;
    bool enabled_ = true;
    bool waitForRelease_ = false;
    bool pushToTalkDown_ = false;
    bool previousChannelDown_ = false;
    bool nextChannelDown_ = false;
};
