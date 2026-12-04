#include "log.h"

#include <cstdio>
#include <cstdlib>

namespace boxarm {

namespace {
int g_level = static_cast<int>(LogLevel::Warn);
bool g_strace = false;

const char* level_name(LogLevel level) {
    switch (level) {
    case LogLevel::Error: return "error";
    case LogLevel::Warn: return "warn";
    case LogLevel::Info: return "info";
    case LogLevel::Debug: return "debug";
    }
    return "?";
}
}  // namespace

void log_init() {
    if (const char* s = std::getenv("BOXARM_LOG")) g_level = std::atoi(s);
    if (const char* s = std::getenv("BOXARM_STRACE")) g_strace = std::atoi(s) != 0;
}

bool log_enabled(LogLevel level) { return static_cast<int>(level) <= g_level; }
bool strace_enabled() { return g_strace; }

void log(LogLevel level, const char* fmt, ...) {
    if (!log_enabled(level)) return;
    std::fprintf(stderr, "[boxarm %s] ", level_name(level));
    va_list ap;
    va_start(ap, fmt);
    std::vfprintf(stderr, fmt, ap);
    va_end(ap);
    std::fputc('\n', stderr);
}

void strace(const char* fmt, ...) {
    if (!g_strace) return;
    std::fputs("[boxarm strace] ", stderr);
    va_list ap;
    va_start(ap, fmt);
    std::vfprintf(stderr, fmt, ap);
    va_end(ap);
    std::fputc('\n', stderr);
}

void fatal(const char* fmt, ...) {
    std::fputs("[boxarm fatal] ", stderr);
    va_list ap;
    va_start(ap, fmt);
    std::vfprintf(stderr, fmt, ap);
    va_end(ap);
    std::fputc('\n', stderr);
    std::exit(127);
}

}  // namespace boxarm
