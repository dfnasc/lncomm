#pragma once

#include "keyboardstate.h"

#include <QByteArray>
#include <QString>

struct ServerSettings {
    QString host;
    quint16 port = 0;
    QString accessKey;

    bool operator==(const ServerSettings&) const = default;
};

// Dispositivo de áudio escolhido. Um id vazio indica o padrão do sistema.
struct AudioDeviceChoice {
    QByteArray id;
    QString name; // exibido quando o dispositivo está desconectado
};

// Taxas de amostragem da voz transmitida, em Hz.
inline constexpr int kVoiceSampleRates[] = {8000, 12000, 16000};
inline constexpr int kDefaultVoiceSampleRate = 8000;

struct AudioSettings {
    AudioDeviceChoice input;
    AudioDeviceChoice output;
    int voiceSampleRate = kDefaultVoiceSampleRate;
};

// Preferências gravadas no perfil do usuário do sistema (QSettings).
namespace Settings {

ServerSettings server();
void setServer(const ServerSettings& server);

AudioSettings audio();
void setAudio(const AudioSettings& audio);

// O canal é lembrado pelo nome, pois o id pode mudar ao reiniciar o servidor.
QString lastChannel();
void setLastChannel(const QString& name);

int volume(); // saída
void setVolume(int percent);
int inputVolume();
void setInputVolume(int percent);

HotkeyCombo pushToTalk(const HotkeyCombo& fallback);
void setPushToTalk(const HotkeyCombo& combo);
HotkeyCombo previousChannel(const HotkeyCombo& fallback);
void setPreviousChannel(const HotkeyCombo& combo);
HotkeyCombo nextChannel(const HotkeyCombo& fallback);
void setNextChannel(const HotkeyCombo& combo);

} // namespace Settings
