#pragma once

#include <QByteArray>
#include <QObject>

#include <memory>

// Avisa quando o volume de um dispositivo de saída muda no sistema (teclas de
// volume, configurações ou outro programa). Disponível só no Windows; nas outras
// plataformas, nunca emite o sinal.
class OutputVolumeMonitor : public QObject
{
    Q_OBJECT

public:
    explicit OutputVolumeMonitor(QObject* parent = nullptr);
    ~OutputVolumeMonitor() override;

    // Id do dispositivo a acompanhar (QAudioDevice::id()); vazio = nenhum.
    // Chame de novo quando a lista de dispositivos mudar, mesmo com o mesmo id.
    void setDevice(const QByteArray& id);

signals:
    void volumeChanged(); // volume alterado, ou som ativado ou desativado

private:
    struct Private;
    std::unique_ptr<Private> d_;
};
