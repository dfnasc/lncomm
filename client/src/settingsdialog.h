#pragma once

#include "settings.h"

#include <QDialog>

class QLineEdit;
class QPushButton;
class QSpinBox;

class SettingsDialog : public QDialog
{
    Q_OBJECT

public:
    explicit SettingsDialog(const ServerSettings& settings, QWidget* parent = nullptr);
    ServerSettings settings() const;

private:
    void validate();

    QLineEdit* host_;
    QSpinBox* port_;
    QLineEdit* accessKey_;
    QPushButton* okButton_;
};
