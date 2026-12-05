#pragma once

#include <log/color.h>
#include <log/config/macros.h>
#include <log/core/error.h>
#include <log/declarations/concepts.h>
#include <log/declarations/enums.h>
#include <log/declarations/structs.h>
#include <log/export.h>
#include <log/format.h>
#include <log/logger.h>
#include <log/options.h>
#include <log/presets.h>
#include <log/sink.h>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <system_error>
#include <type_traits>
#include <utility>

LCF_LOG_EXPORT
namespace lcf::log {

LCF_LOG_API int version() noexcept;

// Process-wide module lifecycle: configure once in main(), effective across all translation units.
LCF_LOG_API std::error_code configure(LogOptions options) noexcept;
LCF_LOG_API void shutdown() noexcept;
LCF_LOG_API bool is_configured() noexcept;

LCF_LOG_API Logger & default_logger();
LCF_LOG_API std::shared_ptr<ConsoleSink> default_console_sink();
LCF_LOG_API void set_level(Level level) noexcept;
LCF_LOG_API void flush() noexcept;

// External-thread / async-service driver hooks for the global logger.
LCF_LOG_API StepReport drive_one() noexcept;
LCF_LOG_API StepReport drive_batch(std::size_t max_count) noexcept;
LCF_LOG_API StepReport drain_all() noexcept;
LCF_LOG_API void request_stop() noexcept;
LCF_LOG_API bool is_stop_requested() noexcept;
LCF_LOG_API bool is_stopped() noexcept;
LCF_LOG_API bool is_idle() noexcept;
LCF_LOG_API bool has_pending() noexcept;
LCF_LOG_API bool can_wait() noexcept;
LCF_LOG_API std::size_t get_pending_count() noexcept;
LCF_LOG_API std::uint64_t get_dropped_count() noexcept;

// RAII lifecycle guard (analogous to lcf::async::ContextGuard) that stops and drains on scope exit.
class LogGuard
{
public:
    ~LogGuard() noexcept { shutdown(); }
    LogGuard() noexcept = default;
    LogGuard(const LogGuard &) = delete;
    LogGuard(LogGuard &&) = delete;
    LogGuard & operator=(const LogGuard &) = delete;
    LogGuard & operator=(LogGuard &&) = delete;
};

template <auto Style = TextStyle::eDefault, typename... Args>
requires color_style_c<decltype(Style)>
void log(Level level, std::type_identity_t<FormatLocation<Args...>> fl, Args &&... args)
{
    if (not is_compiled_level(level)) { return; }
    default_logger().log<Style, Args...>(level, fl, std::forward<Args>(args)...);
}

template <auto Style = TextStyle::eDefault, typename... Args>
requires color_style_c<decltype(Style)>
constexpr void trace(
    [[maybe_unused]] std::type_identity_t<ActiveFormatLocation<Level::eTrace, Args...>> fl,
    [[maybe_unused]] Args &&... args)
{
    if constexpr (is_compiled_level(Level::eTrace)) {
        default_logger().trace<Style, Args...>(fl, std::forward<Args>(args)...);
    }
}

template <auto Style = TextStyle::eDefault, typename... Args>
requires color_style_c<decltype(Style)>
constexpr void debug(
    [[maybe_unused]] std::type_identity_t<ActiveFormatLocation<Level::eDebug, Args...>> fl,
    [[maybe_unused]] Args &&... args)
{
    if constexpr (is_compiled_level(Level::eDebug)) {
        default_logger().debug<Style, Args...>(fl, std::forward<Args>(args)...);
    }
}

template <auto Style = TextStyle::eDefault, typename... Args>
requires color_style_c<decltype(Style)>
constexpr void info(
    [[maybe_unused]] std::type_identity_t<ActiveFormatLocation<Level::eInfo, Args...>> fl,
    [[maybe_unused]] Args &&... args)
{
    if constexpr (is_compiled_level(Level::eInfo)) {
        default_logger().info<Style, Args...>(fl, std::forward<Args>(args)...);
    }
}

template <auto Style = TextStyle::eDefault, typename... Args>
requires color_style_c<decltype(Style)>
constexpr void warn(
    [[maybe_unused]] std::type_identity_t<ActiveFormatLocation<Level::eWarn, Args...>> fl,
    [[maybe_unused]] Args &&... args)
{
    if constexpr (is_compiled_level(Level::eWarn)) {
        default_logger().warn<Style, Args...>(fl, std::forward<Args>(args)...);
    }
}

template <auto Style = TextStyle::eDefault, typename... Args>
requires color_style_c<decltype(Style)>
constexpr void error(
    [[maybe_unused]] std::type_identity_t<ActiveFormatLocation<Level::eError, Args...>> fl,
    [[maybe_unused]] Args &&... args)
{
    if constexpr (is_compiled_level(Level::eError)) {
        default_logger().error<Style, Args...>(fl, std::forward<Args>(args)...);
    }
}

template <auto Style = TextStyle::eDefault, typename... Args>
requires color_style_c<decltype(Style)>
constexpr void critical(
    [[maybe_unused]] std::type_identity_t<ActiveFormatLocation<Level::eCritical, Args...>> fl,
    [[maybe_unused]] Args &&... args)
{
    if constexpr (is_compiled_level(Level::eCritical)) {
        default_logger().critical<Style, Args...>(fl, std::forward<Args>(args)...);
    }
}

} // namespace lcf::log
