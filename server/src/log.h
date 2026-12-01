#pragma once

#include <syslog.h>

namespace lncomm {

// Por padrão escreve em stderr (capturado pelo journald). No modo --daemon,
// em que não há terminal, usa o syslog.
void logToSyslog();

// "priority" é uma das constantes do syslog: LOG_INFO, LOG_WARNING, LOG_ERR.
void logMessage(int priority, const char* format, ...) __attribute__((format(printf, 2, 3)));

} // namespace lncomm
