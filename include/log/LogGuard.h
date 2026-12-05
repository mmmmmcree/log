#pragma once

#include <log/config/macros.h>
#include <log/export.h>

LCF_LOG_EXPORT
namespace lcf::log {

// RAII lifecycle guard that stops and drains the global logger on scope exit.
class LogGuard
{
public:
    LCF_LOG_API ~LogGuard() noexcept;
    LogGuard() noexcept = default;
    LogGuard(const LogGuard &) = delete;
    LogGuard(LogGuard &&) = delete;
    LogGuard & operator=(const LogGuard &) = delete;
    LogGuard & operator=(LogGuard &&) = delete;
};

} // namespace lcf::log
