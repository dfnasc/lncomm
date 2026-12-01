#pragma once

#include "settings.h"

#include <QDialog>
#include <QMediaDevices>

class QComboBox;
class QLineEdit;
class QPushButton;
class QSpinBox;

class SettingsDialog : public QDialog
{
    Q_OBJECT

public:
    SettingsDialog(const ServerSettings& server, const AudioSettings& audio,
                   QWidget* parent = nullptr);
    ServerSettings server() const;
    AudioSettings audio() const;

private:
    void validate();
    void updateInputs(const AudioDeviceChoice& selected);
    void updateOutputs(const AudioDeviceChoice& selected);

    const ServerSettings initialServer_;
    QMediaDevices mediaDevices_; // avisa quando um dispositivo é conectado ou removido
    QLineEdit* host_;
    QSpinBox* port_;
    QLineEdit* accessKey_;
    QComboBox* input_;
    QComboBox* output_;
    QComboBox* voiceSampleRate_;
    QPushButton* okButton_;
};
