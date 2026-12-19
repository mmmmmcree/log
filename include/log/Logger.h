#pragma once

#include <log/AnySink.h>
#include <log/config/macros.h>
#include <log/declarations/enums.h>
#include <log/declarations/structs.h>
#include <log/export.h>
#include <log/options.h>
#include <log/sinks.h>
#include <log/utils/AnyWakeableRef.h>
#include <log/utils/handle.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <format>
#include <source_location>
#include <span>
#include <string_view>
#include <system_error>
#include <type_traits>
#include <utility>

LCF_LOG_EXPORT
namespace lcf::log::details {

struct LoggerImpl;

} // namespace lcf::log::details

LCF_LOG_EXPORT
namespace lcf::log::utils {

template <>
struct shared_handle_traits<log::details::LoggerImpl *>
{
    LCF_LOG_API static void retain(log::details::LoggerImpl * impl_p) noexcept;
    LCF_LOG_API static void release(log::details::LoggerImpl * impl_p) noexcept;
};

} // namespace lcf::log::utils

LCF_LOG_EXPORT
namespace lcf::log {

class Logger;

[[nodiscard]] LCF_LOG_API std::expected<Logger, std::error_code> make_logger(const LogOptions & options = {}) noexcept;

class Logger
{
    friend LCF_LOG_API std::expected<Logger, std::error_code> make_logger(const LogOptions & options) noexcept;
public:
    ~Logger() noexcept = default;
    Logger() noexcept = default;
    Logger(const Logger &) noexcept = default;
    Logger(Logger &&) noexcept = default;
    Logger & operator=(const Logger &) noexcept = default;
    Logger & operator=(Logger &&) noexcept = default;
    explicit operator bool() const noexcept { return static_cast<bool>(m_impl_sh); }
    bool operator==(const Logger &) const noexcept = default;
public:
    LCF_LOG_API std::string_view getName() const noexcept;
    LCF_LOG_API void setLevel(Level level) noexcept;
    LCF_LOG_API Level getLevel() const noexcept;
    LCF_LOG_API void setFlushLevel(Level level) noexcept;
    LCF_LOG_API Level getFlushLevel() const noexcept;
    LCF_LOG_API bool shouldLog(Level level) const noexcept;
    LCF_LOG_API DispatchMode getDispatchMode() const noexcept;
    LCF_LOG_API ConsoleSink getConsoleSink() const noexcept;
    LCF_LOG_API FileSink getFileSink(std::size_t index = 0) const noexcept;
    LCF_LOG_API std::size_t getFileSinkCount() const noexcept;
    LCF_LOG_API void addSink(AnySink sink);
    LCF_LOG_API void clearSinks();
    LCF_LOG_API void flush() noexcept;
    // Logger never owns or spawns threads; callers dispatch queued records externally.
    LCF_LOG_API void setWakeTarget(utils::AnyWakeableRef wake_target) noexcept;
    LCF_LOG_API std::size_t dispatchQueued(std::size_t max_count) noexcept;
    LCF_LOG_API std::size_t drainQueued() noexcept;
    LCF_LOG_API void requestStop() noexcept;
    LCF_LOG_API bool isStopRequested() const noexcept;
    LCF_LOG_API bool isStopped() const noexcept;
    LCF_LOG_API bool hasPending() const noexcept;
    LCF_LOG_API std::size_t getPendingCount() const noexcept;
    LCF_LOG_API std::uint64_t getDroppedCount() const noexcept;
    // In DispatchMode::eQueued, custom_palette must remain valid until queued dispatch completes.
    LCF_LOG_API void logVFormat(Level level, std::source_location location, std::string_view format_str, std::format_args args, TextStyle style = TextStyle::eDefault, std::span<const Rgb> custom_palette = {});
    LCF_LOG_API void logRaw(Level level, std::source_location location, std::string_view message, TextStyle style = TextStyle::eDefault, std::span<const Rgb> custom_palette = {});
public:
    template <ColorStyle Style = default_style, typename... Args>
    void log(Level level, std::type_identity_t<FormatLocation<Args...>> format_location, Args &&... args)
    {
        if (not is_compiled_level(level) or not this->shouldLog(level)) { return; }
        if constexpr (not Style.hasCustomStops()) {
            this->logVFormat(level, format_location.getLocation(), format_location.getFormatString(), std::make_format_args(args...), Style.getStyle(), {});
        } else {
            static constexpr auto k_stops = Style.template toArray<Style.getStopCount()>();
            this->logVFormat(level, format_location.getLocation(), format_location.getFormatString(), std::make_format_args(args...), TextStyle::eDefault, k_stops);
        }
    }
    template <ColorStyle Style = default_style, typename... Args>
    constexpr void trace([[maybe_unused]] std::type_identity_t<ActiveFormatLocation<Level::eTrace, Args...>> format_location, [[maybe_unused]] Args &&... args)
    {
        if constexpr (is_compiled_level(Level::eTrace)) { this->log<Style, Args...>(Level::eTrace, format_location, std::forward<Args>(args)...); }
    }
    template <ColorStyle Style = default_style, typename... Args>
    constexpr void debug([[maybe_unused]] std::type_identity_t<ActiveFormatLocation<Level::eDebug, Args...>> format_location, [[maybe_unused]] Args &&... args)
    {
        if constexpr (is_compiled_level(Level::eDebug)) { this->log<Style, Args...>(Level::eDebug, format_location, std::forward<Args>(args)...); }
    }
    template <ColorStyle Style = default_style, typename... Args>
    constexpr void info([[maybe_unused]] std::type_identity_t<ActiveFormatLocation<Level::eInfo, Args...>> format_location, [[maybe_unused]] Args &&... args)
    {
        if constexpr (is_compiled_level(Level::eInfo)) { this->log<Style, Args...>(Level::eInfo, format_location, std::forward<Args>(args)...); }
    }
    template <ColorStyle Style = default_style, typename... Args>
    constexpr void warn([[maybe_unused]] std::type_identity_t<ActiveFormatLocation<Level::eWarn, Args...>> format_location, [[maybe_unused]] Args &&... args)
    {
        if constexpr (is_compiled_level(Level::eWarn)) { this->log<Style, Args...>(Level::eWarn, format_location, std::forward<Args>(args)...); }
    }
    template <ColorStyle Style = default_style, typename... Args>
    constexpr void error([[maybe_unused]] std::type_identity_t<ActiveFormatLocation<Level::eError, Args...>> format_location, [[maybe_unused]] Args &&... args)
    {
        if constexpr (is_compiled_level(Level::eError)) { this->log<Style, Args...>(Level::eError, format_location, std::forward<Args>(args)...); }
    }
    template <ColorStyle Style = default_style, typename... Args>
    constexpr void critical([[maybe_unused]] std::type_identity_t<ActiveFormatLocation<Level::eCritical, Args...>> format_location, [[maybe_unused]] Args &&... args)
    {
        if constexpr (is_compiled_level(Level::eCritical)) { this->log<Style, Args...>(Level::eCritical, format_location, std::forward<Args>(args)...); }
    }
private:
    explicit Logger(utils::SharedHandle<details::LoggerImpl *> impl_sh) noexcept : m_impl_sh(std::move(impl_sh)) {}
private:
    utils::SharedHandle<details::LoggerImpl *> m_impl_sh {};
};

static_assert(sizeof(Logger) == sizeof(void *));

} // namespace lcf::log
