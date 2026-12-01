#include "settingsdialog.h"

#include "lncomm/protocol.h"

#include <QAudioDevice>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLineEdit>
#include <QPushButton>
#include <QSpinBox>

namespace {

constexpr int kNameRole = Qt::UserRole + 1; // nome sem "(desconectado)"

QComboBox* createDeviceCombo()
{
    // Nomes longos não devem alargar a janela.
    auto* combo = new QComboBox;
    combo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    combo->setMinimumContentsLength(32);
    return combo;
}

void addDevice(QComboBox* combo, const QString& text, const AudioDeviceChoice& device)
{
    combo->addItem(text, device.id);
    combo->setItemData(combo->count() - 1, device.name, kNameRole);
}

void fillDevices(QComboBox* combo, const QList<QAudioDevice>& devices,
                 const AudioDeviceChoice& selected)
{
    combo->clear();
    addDevice(combo, SettingsDialog::tr("Padrão do sistema"), {});
    int index = selected.id.isEmpty() ? 0 : -1;
    for (const QAudioDevice& device : devices) {
        if (device.id() == selected.id)
            index = combo->count();
        addDevice(combo, device.description(), {device.id(), device.description()});
    }
    if (index < 0) {
        // Mantém a escolha, que volta a valer quando ele for reconectado.
        index = combo->count();
        addDevice(combo, SettingsDialog::tr("%1 (desconectado)").arg(selected.name), selected);
    }
    combo->setCurrentIndex(index);
}

AudioDeviceChoice selectedDevice(const QComboBox* combo)
{
    return {combo->currentData().toByteArray(), combo->currentData(kNameRole).toString()};
}

} // namespace

SettingsDialog::SettingsDialog(const ServerSettings& server, const AudioSettings& audio,
                               QWidget* parent)
    : QDialog(parent)
    , initialServer_(server)
    , host_(new QLineEdit(server.host))
    , port_(new QSpinBox)
    , accessKey_(new QLineEdit(server.accessKey))
    , input_(createDeviceCombo())
    , output_(createDeviceCombo())
    , voiceSampleRate_(new QComboBox)
{
    setWindowTitle(tr("Configurações"));
    setMinimumWidth(360);

    host_->setPlaceholderText(tr("Nome ou endereço IP"));
    port_->setRange(1, 65535);
    port_->setValue(server.port);
    accessKey_->setEchoMode(QLineEdit::Password);
    accessKey_->setPlaceholderText(tr("Fornecida pelo administrador"));

    updateInputs(audio.input);
    updateOutputs(audio.output);
    voiceSampleRate_->addItem(tr("8 kHz (padrão, menor uso de rede)"), 8000);
    voiceSampleRate_->addItem(tr("12 kHz (intermediária)"), 12000);
    voiceSampleRate_->addItem(tr("16 kHz (voz mais nítida)"), 16000);
    voiceSampleRate_->setCurrentIndex(voiceSampleRate_->findData(audio.voiceSampleRate));
    voiceSampleRate_->setToolTip(tr("Vale para a voz que você transmite. Se a sua conexão "
                                    "estiver ruim, use uma taxa menor."));
    connect(&mediaDevices_, &QMediaDevices::audioInputsChanged, this,
            [this] { updateInputs(selectedDevice(input_)); });
    connect(&mediaDevices_, &QMediaDevices::audioOutputsChanged, this,
            [this] { updateOutputs(selectedDevice(output_)); });

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    okButton_ = buttons->button(QDialogButtonBox::Ok);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(host_, &QLineEdit::textChanged, this, &SettingsDialog::validate);
    connect(port_, &QSpinBox::valueChanged, this, &SettingsDialog::validate);
    connect(accessKey_, &QLineEdit::textChanged, this, &SettingsDialog::validate);

    auto* layout = new QFormLayout(this);
    layout->addRow(tr("Endereço do servidor:"), host_);
    layout->addRow(tr("Porta:"), port_);
    layout->addRow(tr("Chave de acesso:"), accessKey_);
    layout->addRow(tr("Entrada de áudio (microfone):"), input_);
    layout->addRow(tr("Saída de áudio:"), output_);
    layout->addRow(tr("Qualidade da sua voz:"), voiceSampleRate_);
    layout->addRow(buttons);

    validate();
}

ServerSettings SettingsDialog::server() const
{
    return {host_->text().trimmed(), quint16(port_->value()), accessKey_->text().trimmed()};
}

AudioSettings SettingsDialog::audio() const
{
    return {selectedDevice(input_), selectedDevice(output_),
            voiceSampleRate_->currentData().toInt()};
}

void SettingsDialog::updateInputs(const AudioDeviceChoice& selected)
{
    fillDevices(input_, QMediaDevices::audioInputs(), selected);
}

void SettingsDialog::updateOutputs(const AudioDeviceChoice& selected)
{
    fillDevices(output_, QMediaDevices::audioOutputs(), selected);
}

void SettingsDialog::validate()
{
    const ServerSettings current = server();
    const bool validKey =
        std::size_t(current.accessKey.toUtf8().size()) >= lncomm::kMinAccessKeyLength;
    // Sem mudanças no servidor, permite salvar só as opções de áudio.
    okButton_->setEnabled(current == initialServer_ || (!current.host.isEmpty() && validKey));
}
