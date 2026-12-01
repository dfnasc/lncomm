#pragma once

#include "channelpicker.h"
#include "keyboardstate.h"
#include "radioclient.h"
#include "transmissionbanner.h"

#include <QSystemTrayIcon>
#include <QTimer>
#include <QWidget>

class HotkeyEdit;
class QComboBox;
class QGroupBox;
class QLabel;
class QListWidget;
class QSlider;

// Painel único da aplicação. Fechar a janela a esconde na bandeja; para
// encerrar, usa-se o item "Sair" do menu da bandeja.
class MainWindow : public QWidget
{
    Q_OBJECT

public:
    explicit MainWindow(QWidget* parent = nullptr);

    // Emite os valores salvos; chamar depois de conectar os sinais ao Engine.
    void applySavedSettings();
    void showPanel();

public slots:
    void onStateChanged(RadioClient::State state, const QString& message);
    void onChannelsChanged(const QList<ChannelInfo>& channels);
    void onParticipantsChanged(const QList<Participant>& participants);
    void onSpeakersChanged(const QSet<quint16>& speakers);
    void onTransmittingChanged(bool transmitting);
    void onAudioError(const QString& message);
    // Avança ou volta na lista de canais, de forma circular.
    void stepChannel(int step);
    // Pede o beep de volume, sem deixar que um interrompa o outro.
    void requestVolumePreview();

signals:
    void connectRequested(const QString& host, quint16 port, const QString& accessKey);
    void channelSelected(quint16 channel);
    void audioDevicesChanged(const QByteArray& inputId, const QByteArray& outputId);
    void voiceSampleRateChanged(int sampleRate);
    void inputVolumeChanged(int percent);
    void volumeChanged(int percent);
    void volumePreviewRequested();
    void hotkeysChanged(const HotkeySet& hotkeys);
    void hotkeysEnabledChanged(bool enabled);

protected:
    void closeEvent(QCloseEvent* event) override;
    void changeEvent(QEvent* event) override;
    void showEvent(QShowEvent* event) override;
    void hideEvent(QHideEvent* event) override;

private:
    void createLayout(bool hotkeysAvailable);
    void createTray();
    void openSettings();
    void quit();
    void onChannelIndexChanged(int index);
    void loadHotkeys(const HotkeySet& defaults);
    HotkeySet hotkeys() const;
    void changeHotkey(HotkeyEdit* edit, const HotkeyCombo& combo);
    bool isInBackground() const; // minimizada ou na bandeja
    void onBackgroundChanged();
    void updateStatus();
    void updateParticipants();
    void updateBanner();

    QLabel* statusLabel_;
    QLabel* messageLabel_;
    QComboBox* channelCombo_;
    QGroupBox* participantsGroup_;
    QListWidget* participantsList_;
    QSlider* volumeSlider_;
    QLabel* volumeLabel_;
    QTimer volumePreviewTimer_; // ativo por um intervalo após cada beep
    bool volumePreviewPending_ = false;
    QSlider* inputVolumeSlider_;
    QLabel* inputVolumeLabel_;
    HotkeyEdit* pushToTalkEdit_;
    HotkeyEdit* previousChannelEdit_;
    HotkeyEdit* nextChannelEdit_;
    QSystemTrayIcon* tray_;
    TransmissionBanner banner_;
    ChannelPicker channelPicker_;

    RadioClient::State state_ = RadioClient::State::Offline;
    QString message_;
    QList<Participant> participants_;
    QSet<quint16> speakers_;
    bool transmitting_ = false;
    bool trayHintShown_ = false;
    bool quitting_ = false;
};
