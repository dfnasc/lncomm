#include "audioengine.h"
#include "engine.h"
#include "mainwindow.h"
#include "outputvolumemonitor.h"

#include <QApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QLocalServer>
#include <QLocalSocket>
#include <QMediaDevices>
#include <QThread>

#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace {

// Nome por usuário do sistema, para não misturar sessões diferentes.
QString instanceName()
{
    const QByteArray hash =
        QCryptographicHash::hash(QDir::homePath().toUtf8(), QCryptographicHash::Sha256);
    return QStringLiteral("lncomm-client-") + QString::fromLatin1(hash.toHex().left(16));
}

} // namespace

int main(int argc, char* argv[])
{
    QApplication app(argc, argv);
    QApplication::setOrganizationName(QStringLiteral("lncomm"));
    QApplication::setApplicationName(QStringLiteral("lncomm-client"));
    QApplication::setApplicationVersion(QStringLiteral(LNCOMM_VERSION));
    QApplication::setQuitOnLastWindowClosed(false);

    // Instância única: uma segunda cópia usaria a mesma chave e derrubaria a
    // primeira. Em vez disso, apenas reabre a janela que está na bandeja.
    const QString name = instanceName();
    {
        QLocalSocket probe;
        probe.connectToServer(name);
        if (probe.waitForConnected(300))
            return 0;
    }
    QLocalServer instanceServer;
    instanceServer.setSocketOptions(QLocalServer::UserAccessOption);
    QLocalServer::removeServer(name); // sobra de um encerramento anormal
    instanceServer.listen(name);

#ifdef Q_OS_WIN
    // Avisa o instalador de que o cliente está aberto (AppMutex em
    // installer/lncomm-client.iss). O Windows o libera quando o processo acaba.
    CreateMutexW(nullptr, FALSE, L"lncomm-client-running");
#endif

    MainWindow window;
    QObject::connect(&instanceServer, &QLocalServer::newConnection, &window, [&] {
        while (QLocalSocket* socket = instanceServer.nextPendingConnection())
            socket->deleteLater();
        window.showPanel();
    });

    QThread engineThread;
    engineThread.setObjectName(QStringLiteral("engine"));
    auto* engine = new Engine;
    engine->moveToThread(&engineThread);
    QObject::connect(&engineThread, &QThread::started, engine, &Engine::start);
    QObject::connect(&engineThread, &QThread::finished, engine, &QObject::deleteLater);

    QObject::connect(&window, &MainWindow::connectRequested, engine, &Engine::connectToServer);
    QObject::connect(&window, &MainWindow::channelSelected, engine, &Engine::selectChannel);
    QObject::connect(&window, &MainWindow::audioDevicesChanged, engine,
                     &Engine::setAudioDevices);
    QObject::connect(&window, &MainWindow::voiceSampleRateChanged, engine,
                     &Engine::setVoiceSampleRate);
    QObject::connect(&window, &MainWindow::inputVolumeChanged, engine, &Engine::setInputVolume);
    QObject::connect(&window, &MainWindow::volumeChanged, engine, &Engine::setVolume);
    QObject::connect(&window, &MainWindow::volumePreviewRequested, engine,
                     &Engine::previewVolume);
    QObject::connect(&window, &MainWindow::hotkeysChanged, engine, &Engine::setHotkeys);
    QObject::connect(&window, &MainWindow::hotkeysEnabledChanged, engine,
                     &Engine::setHotkeysEnabled);

    QObject::connect(engine, &Engine::stateChanged, &window, &MainWindow::onStateChanged);
    QObject::connect(engine, &Engine::channelsChanged, &window, &MainWindow::onChannelsChanged);
    QObject::connect(engine, &Engine::participantsChanged, &window,
                     &MainWindow::onParticipantsChanged);
    QObject::connect(engine, &Engine::speakersChanged, &window, &MainWindow::onSpeakersChanged);
    QObject::connect(engine, &Engine::transmittingChanged, &window,
                     &MainWindow::onTransmittingChanged);
    QObject::connect(engine, &Engine::nextChannelRequested, &window,
                     &MainWindow::selectNextChannel);
    QObject::connect(engine, &Engine::audioError, &window, &MainWindow::onAudioError);

    // Criado na thread principal, que também inicializa o backend de áudio.
    QMediaDevices mediaDevices;
    QObject::connect(&mediaDevices, &QMediaDevices::audioOutputsChanged, engine,
                     &Engine::onOutputDevicesChanged);

    // O beep também toca quando o volume muda no sistema, no dispositivo em uso.
    OutputVolumeMonitor volumeMonitor;
    QByteArray outputId;
    const auto updateVolumeMonitor = [&] {
        volumeMonitor.setDevice(AudioEngine::findOutputDevice(outputId).id());
    };
    QObject::connect(&window, &MainWindow::audioDevicesChanged, &volumeMonitor,
                     [&](const QByteArray&, const QByteArray& id) {
                         outputId = id;
                         updateVolumeMonitor();
                     });
    QObject::connect(&mediaDevices, &QMediaDevices::audioOutputsChanged, &volumeMonitor,
                     updateVolumeMonitor);
    QObject::connect(&volumeMonitor, &OutputVolumeMonitor::volumeChanged, &window,
                     &MainWindow::requestVolumePreview);

    engineThread.start(QThread::TimeCriticalPriority);
    window.applySavedSettings();
    window.show();

    const int result = QApplication::exec();

    // Despede-se do servidor e fecha o áudio na própria thread do motor.
    QMetaObject::invokeMethod(engine, &Engine::shutdown, Qt::BlockingQueuedConnection);
    engineThread.quit();
    engineThread.wait();
    return result;
}
