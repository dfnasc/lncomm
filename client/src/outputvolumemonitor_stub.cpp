#include "outputvolumemonitor.h"

struct OutputVolumeMonitor::Private {};

OutputVolumeMonitor::OutputVolumeMonitor(QObject* parent)
    : QObject(parent)
{
}

OutputVolumeMonitor::~OutputVolumeMonitor() = default;

void OutputVolumeMonitor::setDevice(const QByteArray&) {}
