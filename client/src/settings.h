#pragma once

#include "keyboardstate.h"

#include <QString>

struct ServerSettings {
    QString host;
    quint16 port = 0;
    QString accessKey;
};

// Preferências gravadas no perfil do usuário do sistema (QSettings).
namespace Settings {

ServerSettings server();
void setServer(const ServerSettings& server);

// O canal é lembrado pelo nome, pois o id pode mudar ao reiniciar o servidor.
QString lastChannel();
void setLastChannel(const QString& name);

int volume();
void setVolume(int percent);

HotkeyCombo pushToTalk(const HotkeyCombo& fallback);
void setPushToTalk(const HotkeyCombo& combo);
HotkeyCombo nextChannel(const HotkeyCombo& fallback);
void setNextChannel(const HotkeyCombo& combo);

} // namespace Settings
