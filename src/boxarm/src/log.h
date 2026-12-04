#pragma once

#include <cstdarg>

namespace boxarm {

enum class LogLevel { Error = 0, Warn = 1, Info = 2, Debug = 3 };

// BOXARM_LOG=0..3 (default 1: errors and warnings).
// BOXARM_STRACE=1 logs every guest syscall / Mach trap.
void log_init();
bool log_enabled(LogLevel level);
bool strace_enabled();

[[gnu::format(printf, 2, 3)]] void log(LogLevel level, const char* fmt, ...);
[[gnu::format(printf, 1, 2)]] void strace(const char* fmt, ...);
[[noreturn, gnu::format(printf, 1, 2)]] void fatal(const char* fmt, ...);

}  // namespace boxarm

#define BOXARM_ERROR(...) ::boxarm::log(::boxarm::LogLevel::Error, __VA_ARGS__)
#define BOXARM_WARN(...) ::boxarm::log(::boxarm::LogLevel::Warn, __VA_ARGS__)
#define BOXARM_INFO(...) ::boxarm::log(::boxarm::LogLevel::Info, __VA_ARGS__)
#define BOXARM_DEBUG(...) ::boxarm::log(::boxarm::LogLevel::Debug, __VA_ARGS__)
