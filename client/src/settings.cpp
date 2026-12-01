#include "settings.h"

#include "lncomm/protocol.h"

#include <QSettings>
#include <QStringList>

#include <algorithm>
#include <iterator>

namespace {

const QString kHost = QStringLiteral("server/host");
const QString kPort = QStringLiteral("server/port");
const QString kAccessKey = QStringLiteral("server/accessKey");
const QString kLastChannel = QStringLiteral("panel/channel");
const QString kVolume = QStringLiteral("panel/volume");
const QString kInputVolume = QStringLiteral("panel/inputVolume");
const QString kInputDevice = QStringLiteral("audio/input");
const QString kOutputDevice = QStringLiteral("audio/output");
const QString kVoiceSampleRate = QStringLiteral("audio/voiceSampleRate");
const QString kPushToTalk = QStringLiteral("hotkeys/pushToTalk");
const QString kPreviousChannel = QStringLiteral("hotkeys/previousChannel");
const QString kNextChannel = QStringLiteral("hotkeys/nextChannel");

AudioDeviceChoice loadDevice(const QString& name)
{
    const QSettings settings;
    return {settings.value(name + QStringLiteral("Id")).toByteArray(),
            settings.value(name + QStringLiteral("Name")).toString()};
}

void saveDevice(const QString& name, const AudioDeviceChoice& device)
{
    QSettings settings;
    settings.setValue(name + QStringLiteral("Id"), device.id);
    settings.setValue(name + QStringLiteral("Name"), device.name);
}

HotkeyCombo loadCombo(const QString& name, const HotkeyCombo& fallback)
{
    const QStringList values = QSettings().value(name).toStringList();
    HotkeyCombo combo;
    for (const QString& value : values) {
        bool ok = false;
        const quint32 key = value.toUInt(&ok);
        if (!ok)
            return fallback;
        combo.append(key);
    }
    return combo.isEmpty() ? fallback : combo;
}

void saveCombo(const QString& name, const HotkeyCombo& combo)
{
    QStringList values;
    for (const quint32 key : combo)
        values.append(QString::number(key));
    QSettings().setValue(name, values);
}

} // namespace

namespace Settings {

ServerSettings server()
{
    const QSettings settings;
    ServerSettings server;
    server.host = settings.value(kHost).toString();
    const uint port = settings.value(kPort, uint(lncomm::kDefaultPort)).toUInt();
    server.port = port >= 1 && port <= 65535 ? quint16(port) : lncomm::kDefaultPort;
    server.accessKey = settings.value(kAccessKey).toString();
    return server;
}

void setServer(const ServerSettings& server)
{
    QSettings settings;
    settings.setValue(kHost, server.host);
    settings.setValue(kPort, uint(server.port));
    settings.setValue(kAccessKey, server.accessKey);
}

AudioSettings audio()
{
    int sampleRate = QSettings().value(kVoiceSampleRate, kDefaultVoiceSampleRate).toInt();
    if (std::find(std::begin(kVoiceSampleRates), std::end(kVoiceSampleRates), sampleRate)
        == std::end(kVoiceSampleRates)) {
        sampleRate = kDefaultVoiceSampleRate;
    }
    return {loadDevice(kInputDevice), loadDevice(kOutputDevice), sampleRate};
}

void setAudio(const AudioSettings& audio)
{
    saveDevice(kInputDevice, audio.input);
    saveDevice(kOutputDevice, audio.output);
    QSettings().setValue(kVoiceSampleRate, audio.voiceSampleRate);
}

QString lastChannel()
{
    return QSettings().value(kLastChannel).toString();
}

void setLastChannel(const QString& name)
{
    QSettings().setValue(kLastChannel, name);
}

int volume()
{
    return std::clamp(QSettings().value(kVolume, 80).toInt(), 0, 100);
}

void setVolume(int percent)
{
    QSettings().setValue(kVolume, percent);
}

int inputVolume()
{
    return std::clamp(QSettings().value(kInputVolume, 100).toInt(), 0, 100);
}

void setInputVolume(int percent)
{
    QSettings().setValue(kInputVolume, percent);
}

HotkeyCombo pushToTalk(const HotkeyCombo& fallback)
{
    return loadCombo(kPushToTalk, fallback);
}

void setPushToTalk(const HotkeyCombo& combo)
{
    saveCombo(kPushToTalk, combo);
}

HotkeyCombo previousChannel(const HotkeyCombo& fallback)
{
    return loadCombo(kPreviousChannel, fallback);
}

void setPreviousChannel(const HotkeyCombo& combo)
{
    saveCombo(kPreviousChannel, combo);
}

HotkeyCombo nextChannel(const HotkeyCombo& fallback)
{
    return loadCombo(kNextChannel, fallback);
}

void setNextChannel(const HotkeyCombo& combo)
{
    saveCombo(kNextChannel, combo);
}

} // namespace Settings
