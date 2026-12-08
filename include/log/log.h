#pragma once

#include <log/AnySink.h>
#include <log/AnyWakeableRef.h>
#include <log/LogGuard.h>
#include <log/Logger.h>
#include <log/Theme.h>
#include <log/config/defaults.h>
#include <log/config/macros.h>
#include <log/error.h>
#include <log/declarations/concepts.h>
#include <log/declarations/enums.h>
#include <log/declarations/structs.h>
#include <log/export.h>
#include <log/options.h>
#include <log/presets.h>
#include <log/sinks.h>
#include <log/utils/ansi_color.h>
#include <log/utils/format_record.h>

#include <cstddef>
#include <cstdint>
#include <system_error>
#include <type_traits>
#include <utility>

LCF_LOG_EXPORT
namespace lcf::log {

[[nodiscard]] LCF_LOG_API int version() noexcept;
[[nodiscard]] LCF_LOG_API std::error_code configure(const LogOptions & options = {}) noexcept;
LCF_LOG_API void shutdown() noexcept;
[[nodiscard]] LCF_LOG_API bool is_configured() noexcept;
[[nodiscard]] LCF_LOG_API Logger & default_logger();
[[nodiscard]] LCF_LOG_API ConsoleSink default_console_sink();
[[nodiscard]] LCF_LOG_API FileSink default_file_sink(std::size_t index = 0);
LCF_LOG_API void set_level(Level level) noexcept;
LCF_LOG_API void set_flush_level(Level level) noexcept;
LCF_LOG_API void flush() noexcept;
LCF_LOG_API std::size_t dispatch_queued(std::size_t max_count) noexcept;
LCF_LOG_API std::size_t drain_queued() noexcept;
LCF_LOG_API void request_stop() noexcept;
[[nodiscard]] LCF_LOG_API bool is_stop_requested() noexcept;
[[nodiscard]] LCF_LOG_API bool is_stopped() noexcept;
[[nodiscard]] LCF_LOG_API bool has_pending() noexcept;
[[nodiscard]] LCF_LOG_API std::size_t get_pending_count() noexcept;
[[nodiscard]] LCF_LOG_API std::uint64_t get_dropped_count() noexcept;

template <ColorStyle Style = default_style, typename... Args>
void log(Level level, std::type_identity_t<FormatLocation<Args...>> fl, Args &&... args)
{
    if (not is_compiled_level(level)) { return; }
    default_logger().log<Style, Args...>(level, fl, std::forward<Args>(args)...);
}

template <ColorStyle Style = default_style, typename... Args>
constexpr void trace([[maybe_unused]] std::type_identity_t<ActiveFormatLocation<Level::eTrace, Args...>> fl, [[maybe_unused]] Args &&... args)
{
    if constexpr (is_compiled_level(Level::eTrace)) { default_logger().trace<Style, Args...>(fl, std::forward<Args>(args)...); }
}

template <ColorStyle Style = default_style, typename... Args>
constexpr void debug([[maybe_unused]] std::type_identity_t<ActiveFormatLocation<Level::eDebug, Args...>> fl, [[maybe_unused]] Args &&... args)
{
    if constexpr (is_compiled_level(Level::eDebug)) { default_logger().debug<Style, Args...>(fl, std::forward<Args>(args)...); }
}

template <ColorStyle Style = default_style, typename... Args>
constexpr void info([[maybe_unused]] std::type_identity_t<ActiveFormatLocation<Level::eInfo, Args...>> fl, [[maybe_unused]] Args &&... args)
{
    if constexpr (is_compiled_level(Level::eInfo)) { default_logger().info<Style, Args...>(fl, std::forward<Args>(args)...); }
}

template <ColorStyle Style = default_style, typename... Args>
constexpr void warn([[maybe_unused]] std::type_identity_t<ActiveFormatLocation<Level::eWarn, Args...>> fl, [[maybe_unused]] Args &&... args)
{
    if constexpr (is_compiled_level(Level::eWarn)) { default_logger().warn<Style, Args...>(fl, std::forward<Args>(args)...); }
}

template <ColorStyle Style = default_style, typename... Args>
constexpr void error([[maybe_unused]] std::type_identity_t<ActiveFormatLocation<Level::eError, Args...>> fl, [[maybe_unused]] Args &&... args)
{
    if constexpr (is_compiled_level(Level::eError)) { default_logger().error<Style, Args...>(fl, std::forward<Args>(args)...); }
}

template <ColorStyle Style = default_style, typename... Args>
constexpr void critical([[maybe_unused]] std::type_identity_t<ActiveFormatLocation<Level::eCritical, Args...>> fl, [[maybe_unused]] Args &&... args)
{
    if constexpr (is_compiled_level(Level::eCritical)) { default_logger().critical<Style, Args...>(fl, std::forward<Args>(args)...); }
}

} // namespace lcf::log
