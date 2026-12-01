#include "settingsdialog.h"

#include "lncomm/protocol.h"

#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLineEdit>
#include <QPushButton>
#include <QSpinBox>

SettingsDialog::SettingsDialog(const ServerSettings& settings, QWidget* parent)
    : QDialog(parent)
    , host_(new QLineEdit(settings.host))
    , port_(new QSpinBox)
    , accessKey_(new QLineEdit(settings.accessKey))
{
    setWindowTitle(tr("Configurações"));
    setMinimumWidth(360);

    host_->setPlaceholderText(tr("Nome ou endereço IP"));
    port_->setRange(1, 65535);
    port_->setValue(settings.port);
    accessKey_->setEchoMode(QLineEdit::Password);
    accessKey_->setPlaceholderText(tr("Fornecida pelo administrador"));

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    okButton_ = buttons->button(QDialogButtonBox::Ok);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(host_, &QLineEdit::textChanged, this, &SettingsDialog::validate);
    connect(accessKey_, &QLineEdit::textChanged, this, &SettingsDialog::validate);

    auto* layout = new QFormLayout(this);
    layout->addRow(tr("Endereço do servidor:"), host_);
    layout->addRow(tr("Porta:"), port_);
    layout->addRow(tr("Chave de acesso:"), accessKey_);
    layout->addRow(buttons);

    validate();
}

ServerSettings SettingsDialog::settings() const
{
    return {host_->text().trimmed(), quint16(port_->value()), accessKey_->text().trimmed()};
}

void SettingsDialog::validate()
{
    const ServerSettings current = settings();
    const bool validKey =
        std::size_t(current.accessKey.toUtf8().size()) >= lncomm::kMinAccessKeyLength;
    okButton_->setEnabled(!current.host.isEmpty() && validKey);
}
