#include "mainwindow.h"

#include "hotkeyedit.h"
#include "settings.h"
#include "settingsdialog.h"

#include <QApplication>
#include <QCloseEvent>
#include <QComboBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSlider>
#include <QVBoxLayout>

#include <algorithm>

namespace {

const QColor kOfflineColor(0x75, 0x75, 0x75);
const QColor kConnectingColor(0xb2, 0x6a, 0x00);
const QColor kListeningColor(0x2e, 0x7d, 0x32);
const QColor kReceivingColor(0x15, 0x65, 0xc0);
const QColor kTransmittingColor(0xc6, 0x28, 0x28);

constexpr int kMinHotkeyKeys = 2;
constexpr int kVolumePreviewMs = 200; // maior que a duração do beep

// Ícone da aplicação: um ponto emitindo ondas, na cor do estado atual.
QIcon radioIcon(const QColor& color)
{
    QPixmap pixmap(64, 64);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(Qt::NoPen);
    painter.setBrush(color);
    painter.drawEllipse(2, 2, 60, 60);
    painter.setBrush(Qt::white);
    painter.drawEllipse(QPoint(32, 32), 6, 6);
    painter.setBrush(Qt::NoBrush);
    painter.setPen(QPen(Qt::white, 5, Qt::SolidLine, Qt::RoundCap));
    for (const int radius : {14, 22}) {
        const QRect arc(32 - radius, 32 - radius, 2 * radius, 2 * radius);
        painter.drawArc(arc, -45 * 16, 90 * 16);
        painter.drawArc(arc, 135 * 16, 90 * 16);
    }
    return QIcon(pixmap);
}

QIcon dotIcon(const QColor& color)
{
    QPixmap pixmap(32, 32);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(Qt::NoPen);
    painter.setBrush(color);
    painter.drawEllipse(7, 7, 18, 18);
    return QIcon(pixmap);
}

// Cria um controle de 0 a 100% com o valor exibido ao lado.
QHBoxLayout* createVolumeControl(QSlider*& slider, QLabel*& label)
{
    slider = new QSlider(Qt::Horizontal);
    slider->setRange(0, 100);
    label = new QLabel;
    label->setMinimumWidth(label->fontMetrics().horizontalAdvance(MainWindow::tr("100%")));
    label->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    auto* layout = new QHBoxLayout;
    layout->addWidget(slider);
    layout->addWidget(label);
    return layout;
}

// Verdadeiro se pressionar "combo" também acionaria "other", ou vice-versa.
bool conflicts(const HotkeyCombo& combo, const HotkeyCombo& other)
{
    const auto contains = [](const HotkeyCombo& outer, const HotkeyCombo& inner) {
        return !inner.isEmpty()
            && std::all_of(inner.begin(), inner.end(),
                           [&](quint32 key) { return outer.contains(key); });
    };
    return contains(combo, other) || contains(other, combo);
}

} // namespace

MainWindow::MainWindow(QWidget* parent)
    : QWidget(parent)
    , channelPicker_(kReceivingColor)
{
    setWindowTitle(QStringLiteral("lncomm"));

    const auto keyboard = KeyboardState::create();
    createLayout(keyboard->isAvailable());
    createTray();

    volumeSlider_->setValue(Settings::volume());
    volumeLabel_->setText(tr("%1%").arg(volumeSlider_->value()));
    inputVolumeSlider_->setValue(Settings::inputVolume());
    inputVolumeLabel_->setText(tr("%1%").arg(inputVolumeSlider_->value()));
    loadHotkeys(keyboard->defaultHotkeys());

    connect(volumeSlider_, &QSlider::valueChanged, this, [this](int value) {
        volumeLabel_->setText(tr("%1%").arg(value));
        Settings::setVolume(value);
        emit volumeChanged(value);
        requestVolumePreview();
    });
    volumePreviewTimer_.setSingleShot(true);
    volumePreviewTimer_.setInterval(kVolumePreviewMs);
    connect(&volumePreviewTimer_, &QTimer::timeout, this, [this] {
        if (volumePreviewPending_)
            requestVolumePreview();
    });
    connect(inputVolumeSlider_, &QSlider::valueChanged, this, [this](int value) {
        inputVolumeLabel_->setText(tr("%1%").arg(value));
        Settings::setInputVolume(value);
        emit inputVolumeChanged(value);
    });
    connect(channelCombo_, &QComboBox::currentIndexChanged, this,
            &MainWindow::onChannelIndexChanged);
    for (HotkeyEdit* edit : {pushToTalkEdit_, previousChannelEdit_, nextChannelEdit_}) {
        connect(edit, &HotkeyEdit::recordingChanged, this,
                [this](bool recording) { emit hotkeysEnabledChanged(!recording); });
        connect(edit, &HotkeyEdit::comboRecorded, this,
                [this, edit](const HotkeyCombo& combo) { changeHotkey(edit, combo); });
    }
    // Não impede o encerramento da sessão do sistema operacional.
    connect(qApp, &QGuiApplication::commitDataRequest, this, [this] { quitting_ = true; },
            Qt::DirectConnection);

    updateStatus();
    updateParticipants();
}

void MainWindow::createLayout(bool hotkeysAvailable)
{
    statusLabel_ = new QLabel;
    statusLabel_->setAlignment(Qt::AlignCenter);
    messageLabel_ = new QLabel;
    messageLabel_->setAlignment(Qt::AlignCenter);
    messageLabel_->setWordWrap(true);
    messageLabel_->setTextFormat(Qt::PlainText);

    channelCombo_ = new QComboBox;
    channelCombo_->setEnabled(false);

    pushToTalkEdit_ = new HotkeyEdit;
    previousChannelEdit_ = new HotkeyEdit;
    nextChannelEdit_ = new HotkeyEdit;

    auto* form = new QFormLayout;
    form->addRow(tr("Canal:"), channelCombo_);
    form->addRow(tr("Volume de saída:"), createVolumeControl(volumeSlider_, volumeLabel_));
    form->addRow(tr("Volume de entrada:"),
                 createVolumeControl(inputVolumeSlider_, inputVolumeLabel_));
    form->addRow(tr("Transmitir (manter pressionado):"), pushToTalkEdit_);
    form->addRow(tr("Canal anterior:"), previousChannelEdit_);
    form->addRow(tr("Próximo canal:"), nextChannelEdit_);

    participantsList_ = new QListWidget;
    participantsList_->setSelectionMode(QAbstractItemView::NoSelection);
    participantsList_->setFocusPolicy(Qt::NoFocus);
    participantsGroup_ = new QGroupBox;
    auto* participantsLayout = new QVBoxLayout(participantsGroup_);
    participantsLayout->addWidget(participantsList_);

    auto* settingsButton = new QPushButton(tr("Configurações…"));
    connect(settingsButton, &QPushButton::clicked, this, &MainWindow::openSettings);

    auto* layout = new QVBoxLayout(this);
    layout->addWidget(statusLabel_);
    layout->addWidget(messageLabel_);
    layout->addLayout(form);
    if (!hotkeysAvailable) {
        auto* warning = new QLabel(tr("Os atalhos globais não estão disponíveis nesta sessão. "
                                      "No Linux, use uma sessão X11 (Xorg)."));
        warning->setWordWrap(true);
        layout->addWidget(warning);
    }
    layout->addWidget(participantsGroup_, 1);
    layout->addWidget(settingsButton);
    resize(420, 520);
}

void MainWindow::createTray()
{
    auto* menu = new QMenu(this);
    menu->addAction(tr("Abrir"), this, &MainWindow::showPanel);
    menu->addSeparator();
    menu->addAction(tr("Sair"), this, &MainWindow::quit);

    tray_ = new QSystemTrayIcon(this);
    tray_->setContextMenu(menu);
    connect(tray_, &QSystemTrayIcon::activated, this,
            [this](QSystemTrayIcon::ActivationReason reason) {
                if (reason == QSystemTrayIcon::Trigger || reason == QSystemTrayIcon::DoubleClick)
                    showPanel();
            });
}

void MainWindow::applySavedSettings()
{
    tray_->show();
    const AudioSettings audio = Settings::audio();
    emit audioDevicesChanged(audio.input.id, audio.output.id);
    emit voiceSampleRateChanged(audio.voiceSampleRate);
    emit inputVolumeChanged(inputVolumeSlider_->value());
    emit volumeChanged(volumeSlider_->value());
    emit hotkeysChanged(hotkeys());

    const ServerSettings server = Settings::server();
    emit connectRequested(server.host, server.port, server.accessKey);
}

void MainWindow::requestVolumePreview()
{
    // A primeira mudança toca na hora. As seguintes esperam o fim do intervalo e
    // viram um único beep, que assim sempre toca no volume final.
    volumePreviewPending_ = volumePreviewTimer_.isActive();
    if (volumePreviewPending_)
        return;
    volumePreviewTimer_.start();
    emit volumePreviewRequested();
}

void MainWindow::showPanel()
{
    setWindowState(windowState() & ~Qt::WindowMinimized);
    show();
    raise();
    activateWindow();
}

void MainWindow::closeEvent(QCloseEvent* event)
{
    if (quitting_) {
        event->accept();
        return;
    }
    if (!QSystemTrayIcon::isSystemTrayAvailable()) {
        // Sem bandeja não haveria como reabrir a janela nem usar o menu Sair.
        event->accept();
        quit();
        return;
    }

    event->ignore();
    hide();
    if (!trayHintShown_) {
        trayHintShown_ = true;
        tray_->showMessage(tr("O lncomm continua em execução"),
                           tr("Para encerrar, clique com o botão direito no ícone e escolha "
                              "Sair."),
                           QSystemTrayIcon::Information, 4000);
    }
}

void MainWindow::changeEvent(QEvent* event)
{
    QWidget::changeEvent(event);
    if (event->type() == QEvent::WindowStateChange)
        onBackgroundChanged();
}

void MainWindow::showEvent(QShowEvent* event)
{
    QWidget::showEvent(event);
    onBackgroundChanged();
}

void MainWindow::hideEvent(QHideEvent* event)
{
    QWidget::hideEvent(event);
    onBackgroundChanged();
}

bool MainWindow::isInBackground() const
{
    return !isVisible() || isMinimized();
}

void MainWindow::onBackgroundChanged()
{
    if (!isInBackground())
        channelPicker_.hide();
    updateBanner();
}

void MainWindow::quit()
{
    // QApplication::quit() fecha as janelas antes de sair e é cancelado se
    // closeEvent() recusar; por isso a marca vem primeiro.
    quitting_ = true;
    tray_->hide();
    banner_.hide();
    channelPicker_.hide();
    QApplication::quit();
}

void MainWindow::openSettings()
{
    const ServerSettings previous = Settings::server();
    SettingsDialog dialog(previous, Settings::audio(), this);
    if (dialog.exec() != QDialog::Accepted)
        return;

    const AudioSettings audio = dialog.audio();
    Settings::setAudio(audio);
    emit audioDevicesChanged(audio.input.id, audio.output.id);
    emit voiceSampleRateChanged(audio.voiceSampleRate);

    // Mudar só as opções de áudio não derruba a conexão. Sem conexão,
    // OK sempre tenta conectar de novo.
    const ServerSettings server = dialog.server();
    if (server != previous || state_ != RadioClient::State::Online) {
        Settings::setServer(server);
        emit connectRequested(server.host, server.port, server.accessKey);
    }
}

void MainWindow::loadHotkeys(const HotkeySet& defaults)
{
    // Um padrão novo pode conflitar com um atalho que o usuário já tinha
    // escolhido. Nesse caso, ele fica sem definição, para não ser acionado junto.
    const HotkeyCombo pushToTalk = Settings::pushToTalk(defaults.pushToTalk);
    HotkeyCombo next = Settings::nextChannel(defaults.nextChannel);
    if (conflicts(next, pushToTalk))
        next.clear();
    HotkeyCombo previous = Settings::previousChannel(defaults.previousChannel);
    if (conflicts(previous, pushToTalk) || conflicts(previous, next))
        previous.clear();

    pushToTalkEdit_->setCombo(pushToTalk);
    previousChannelEdit_->setCombo(previous);
    nextChannelEdit_->setCombo(next);
}

HotkeySet MainWindow::hotkeys() const
{
    return {pushToTalkEdit_->combo(), previousChannelEdit_->combo(), nextChannelEdit_->combo()};
}

void MainWindow::changeHotkey(HotkeyEdit* edit, const HotkeyCombo& combo)
{
    if (combo.size() < kMinHotkeyKeys) {
        QMessageBox::warning(this, tr("Atalho inválido"),
                             tr("Use uma combinação de pelo menos duas teclas."));
        return;
    }
    for (const HotkeyEdit* other : {pushToTalkEdit_, previousChannelEdit_, nextChannelEdit_}) {
        if (other != edit && conflicts(combo, other->combo())) {
            QMessageBox::warning(this, tr("Atalho em conflito"),
                                 tr("Uma combinação não pode conter a outra, pois os dois "
                                    "atalhos seriam acionados juntos."));
            return;
        }
    }

    edit->setCombo(combo);
    if (edit == pushToTalkEdit_)
        Settings::setPushToTalk(combo);
    else if (edit == previousChannelEdit_)
        Settings::setPreviousChannel(combo);
    else
        Settings::setNextChannel(combo);
    emit hotkeysChanged(hotkeys());
}

// ---------------------------------------------------------------------------
// Canais

void MainWindow::onChannelsChanged(const QList<ChannelInfo>& channels)
{
    channelPicker_.hide(); // a lista exibida pode ter mudado

    // Mantém o canal atual; ao conectar, retoma o último usado.
    const QString preferred =
        channelCombo_->count() > 0 ? channelCombo_->currentText() : Settings::lastChannel();
    {
        const QSignalBlocker blocker(channelCombo_);
        channelCombo_->clear();
        for (const ChannelInfo& channel : channels)
            channelCombo_->addItem(channel.name, uint(channel.id));
        if (!channels.isEmpty()) {
            const int index =
                channelCombo_->findText(preferred, Qt::MatchExactly | Qt::MatchCaseSensitive);
            channelCombo_->setCurrentIndex(std::max(index, 0));
        }
        channelCombo_->setEnabled(!channels.isEmpty());
    }

    // Não altera o canal salvo: a lista fica vazia a cada desconexão.
    const quint16 selected =
        channels.isEmpty() ? quint16(0) : quint16(channelCombo_->currentData().toUInt());
    emit channelSelected(selected);
    updateStatus();
    updateParticipants();
}

void MainWindow::onChannelIndexChanged(int index)
{
    if (index < 0)
        return;
    // Quem falava no canal anterior não pode aparecer como se falasse no novo. O
    // Engine também limpa a lista, mas o aviso dele chega um pouco depois.
    speakers_.clear();
    Settings::setLastChannel(channelCombo_->itemText(index));
    emit channelSelected(quint16(channelCombo_->itemData(index).toUInt()));
    updateStatus();
    updateParticipants();
}

void MainWindow::stepChannel(int step)
{
    const int count = channelCombo_->count();
    if (count == 0)
        return;
    channelCombo_->setCurrentIndex((channelCombo_->currentIndex() + step + count) % count);

    // Mostra a troca para quem está usando outro programa.
    if (isInBackground()) {
        QStringList channels;
        for (int i = 0; i < count; ++i)
            channels.append(channelCombo_->itemText(i));
        channelPicker_.showChannels(channels, channelCombo_->currentIndex());
    } else if (count > 1 && !isActiveWindow()) {
        tray_->showMessage(tr("Canal selecionado"), channelCombo_->currentText(),
                           QSystemTrayIcon::Information, 1500);
    }
}

// ---------------------------------------------------------------------------
// Estado exibido

void MainWindow::onStateChanged(RadioClient::State state, const QString& message)
{
    state_ = state;
    message_ = message;
    updateStatus();
    updateParticipants();
}

void MainWindow::onParticipantsChanged(const QList<Participant>& participants)
{
    participants_ = participants;
    std::sort(participants_.begin(), participants_.end(),
              [](const Participant& a, const Participant& b) {
                  return QString::localeAwareCompare(a.name, b.name) < 0;
              });
    updateParticipants();
    updateBanner();
}

void MainWindow::onSpeakersChanged(const QSet<quint16>& speakers)
{
    speakers_ = speakers;
    updateStatus();
    updateParticipants();
}

void MainWindow::onTransmittingChanged(bool transmitting)
{
    transmitting_ = transmitting;
    updateStatus();
}

void MainWindow::onAudioError(const QString& message)
{
    tray_->showMessage(tr("Problema de áudio"), message, QSystemTrayIcon::Warning, 4000);
}

void MainWindow::updateStatus()
{
    QString text;
    QColor color;
    if (state_ == RadioClient::State::Offline) {
        text = tr("DESCONECTADO");
        color = kOfflineColor;
    } else if (state_ == RadioClient::State::Connecting) {
        text = tr("CONECTANDO");
        color = kConnectingColor;
    } else if (transmitting_) {
        text = tr("TRANSMITINDO");
        color = kTransmittingColor;
    } else if (channelCombo_->count() == 0) {
        text = tr("SEM CANAL");
        color = kConnectingColor;
    } else if (!speakers_.isEmpty()) {
        text = tr("RECEBENDO");
        color = kReceivingColor;
    } else {
        text = tr("ESCUTA");
        color = kListeningColor;
    }

    statusLabel_->setText(text);
    statusLabel_->setStyleSheet(
        QStringLiteral("background:%1; color:white; font-weight:bold; padding:8px; "
                       "border-radius:4px;")
            .arg(color.name()));
    messageLabel_->setText(message_);
    messageLabel_->setVisible(!message_.isEmpty());

    const QIcon icon = radioIcon(color);
    setWindowIcon(icon);
    tray_->setIcon(icon);
    QString toolTip = QStringLiteral("lncomm - ") + text;
    if (channelCombo_->count() > 0)
        toolTip += QLatin1Char('\n') + channelCombo_->currentText();
    tray_->setToolTip(toolTip);
    updateBanner();
}

void MainWindow::updateBanner()
{
    if (quitting_ || state_ != RadioClient::State::Online || channelCombo_->count() == 0) {
        banner_.hide();
        return;
    }
    // Durante a própria transmissão, o áudio recebido fica mudo. Com o painel à
    // vista, ele já mostra que o usuário está transmitindo.
    if (transmitting_ && isInBackground()) {
        banner_.showMessage(kTransmittingColor, channelCombo_->currentText(),
                            tr("Você está transmitindo"));
        return;
    }
    if (transmitting_ || speakers_.isEmpty()) {
        banner_.hide();
        return;
    }

    QStringList names;
    for (const Participant& participant : participants_) {
        if (speakers_.contains(participant.id))
            names.append(participant.name);
    }
    if (names.isEmpty())
        names.append(tr("Participante")); // a lista do canal ainda não chegou
    banner_.showMessage(kReceivingColor, channelCombo_->currentText(),
                        names.join(QStringLiteral(", ")));
}

void MainWindow::updateParticipants()
{
    participantsGroup_->setTitle(tr("Online no canal (%1)").arg(participants_.size()));
    participantsList_->clear();
    for (const Participant& participant : participants_) {
        const bool speaking = speakers_.contains(participant.id);
        QString text = participant.name;
        if (participant.admin)
            text += tr(" (administrador)");
        if (speaking)
            text += tr(" - falando");
        auto* item = new QListWidgetItem(dotIcon(speaking ? kReceivingColor : kListeningColor),
                                         text, participantsList_);
        QFont font = item->font();
        font.setBold(speaking);
        item->setFont(font);
    }
}
