#include "log.h"

#include <cstdarg>
#include <cstdio>

namespace lncomm {
namespace {

bool useSyslog = false;

const char* label(int priority)
{
    switch (priority) {
    case LOG_ERR:
        return "ERRO";
    case LOG_WARNING:
        return "AVISO";
    default:
        return "INFO";
    }
}

} // namespace

void logToSyslog()
{
    openlog("lncomm-server", LOG_PID, LOG_DAEMON);
    useSyslog = true;
}

void logMessage(int priority, const char* format, ...)
{
    va_list args;
    va_start(args, format);
    if (useSyslog) {
        vsyslog(priority, format, args);
    } else {
        std::fprintf(stderr, "[%s] ", label(priority));
        std::vfprintf(stderr, format, args);
        std::fputc('\n', stderr);
    }
    va_end(args);
}

} // namespace lncomm
