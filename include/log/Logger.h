#pragma once

#include <log/AnySink.h>
#include <log/AnyWakeableRef.h>
#include <log/config/macros.h>
#include <log/declarations/enums.h>
#include <log/declarations/structs.h>
#include <log/export.h>
#include <log/options.h>
#include <log/sinks.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <format>
#include <memory>
#include <source_location>
#include <span>
#include <string_view>
#include <system_error>
#include <type_traits>
#include <utility>
#include <vector>

LCF_LOG_EXPORT
namespace lcf::log {

namespace details { struct LoggerAccess; }

class Logger
{
    friend struct details::LoggerAccess;
public:
    LCF_LOG_API ~Logger() noexcept;
    Logger() noexcept = default;
    LCF_LOG_API explicit Logger(std::string_view name, std::vector<AnySink> sinks = {});
    Logger(const Logger &) = default;
    Logger(Logger &&) noexcept = default;
    Logger & operator=(const Logger &) = default;
    Logger & operator=(Logger &&) noexcept = default;
    [[nodiscard]] explicit operator bool() const noexcept { return m_impl_sp != nullptr; }
public:
    [[nodiscard]] LCF_LOG_API std::string_view getName() const noexcept;
    LCF_LOG_API void setLevel(Level level) noexcept;
    [[nodiscard]] LCF_LOG_API Level getLevel() const noexcept;
    LCF_LOG_API void setFlushLevel(Level level) noexcept;
    [[nodiscard]] LCF_LOG_API Level getFlushLevel() const noexcept;
    [[nodiscard]] LCF_LOG_API bool shouldLog(Level level) const noexcept;
    [[nodiscard]] LCF_LOG_API DispatchMode getDispatchMode() const noexcept;
    [[nodiscard]] LCF_LOG_API ConsoleSink getConsoleSink() const noexcept;
    [[nodiscard]] LCF_LOG_API FileSink getFileSink(std::size_t index = 0) const noexcept;
    [[nodiscard]] LCF_LOG_API std::size_t getFileSinkCount() const noexcept;

    LCF_LOG_API void addSink(AnySink sink);
    LCF_LOG_API void clearSinks();
    LCF_LOG_API void flush() noexcept;
    // Logger never owns or spawns threads; callers dispatch queued records externally.
    LCF_LOG_API void setWakeTarget(AnyWakeableRef wake_target) noexcept;
    LCF_LOG_API std::size_t dispatchQueued(std::size_t max_count) noexcept;
    LCF_LOG_API std::size_t drainQueued() noexcept;
    LCF_LOG_API void requestStop() noexcept;
    [[nodiscard]] LCF_LOG_API bool isStopRequested() const noexcept;
    [[nodiscard]] LCF_LOG_API bool isStopped() const noexcept;
    [[nodiscard]] LCF_LOG_API bool hasPending() const noexcept;
    [[nodiscard]] LCF_LOG_API std::size_t getPendingCount() const noexcept;
    [[nodiscard]] LCF_LOG_API std::uint64_t getDroppedCount() const noexcept;
    LCF_LOG_API void logVFormat(Level level, std::source_location location, std::string_view format_str, std::format_args args, TextStyle style = TextStyle::eDefault, std::span<const Rgb> custom_palette = {});
    LCF_LOG_API void logRaw(Level level, std::source_location location, std::string_view message, TextStyle style = TextStyle::eDefault, std::span<const Rgb> custom_palette = {});
public:
    template <ColorStyle Style = default_style, typename... Args>
    void log(Level level, std::type_identity_t<FormatLocation<Args...>> fl, Args &&... args)
    {
        if (not is_compiled_level(level) or not this->shouldLog(level)) { return; }
        if constexpr (not Style.hasCustomStops()) {
            this->logVFormat(level, fl.getLocation(), fl.getFormatString(), std::make_format_args(args...), Style.getStyle(), {});
        } else {
            static constexpr auto k_stops = Style.template toArray<Style.getStopCount()>();
            this->logVFormat(level, fl.getLocation(), fl.getFormatString(), std::make_format_args(args...), TextStyle::eDefault, k_stops);
        }
    }

    template <ColorStyle Style = default_style, typename... Args>
    constexpr void trace([[maybe_unused]] std::type_identity_t<ActiveFormatLocation<Level::eTrace, Args...>> fl, [[maybe_unused]] Args &&... args)
    {
        if constexpr (is_compiled_level(Level::eTrace)) { this->log<Style, Args...>(Level::eTrace, fl, std::forward<Args>(args)...); }
    }

    template <ColorStyle Style = default_style, typename... Args>
    constexpr void debug([[maybe_unused]] std::type_identity_t<ActiveFormatLocation<Level::eDebug, Args...>> fl, [[maybe_unused]] Args &&... args)
    {
        if constexpr (is_compiled_level(Level::eDebug)) { this->log<Style, Args...>(Level::eDebug, fl, std::forward<Args>(args)...); }
    }

    template <ColorStyle Style = default_style, typename... Args>
    constexpr void info([[maybe_unused]] std::type_identity_t<ActiveFormatLocation<Level::eInfo, Args...>> fl, [[maybe_unused]] Args &&... args)
    {
        if constexpr (is_compiled_level(Level::eInfo)) { this->log<Style, Args...>(Level::eInfo, fl, std::forward<Args>(args)...); }
    }

    template <ColorStyle Style = default_style, typename... Args>
    constexpr void warn([[maybe_unused]] std::type_identity_t<ActiveFormatLocation<Level::eWarn, Args...>> fl, [[maybe_unused]] Args &&... args)
    {
        if constexpr (is_compiled_level(Level::eWarn)) { this->log<Style, Args...>(Level::eWarn, fl, std::forward<Args>(args)...); }
    }

    template <ColorStyle Style = default_style, typename... Args>
    constexpr void error([[maybe_unused]] std::type_identity_t<ActiveFormatLocation<Level::eError, Args...>> fl, [[maybe_unused]] Args &&... args)
    {
        if constexpr (is_compiled_level(Level::eError)) { this->log<Style, Args...>(Level::eError, fl, std::forward<Args>(args)...); }
    }

    template <ColorStyle Style = default_style, typename... Args>
    constexpr void critical([[maybe_unused]] std::type_identity_t<ActiveFormatLocation<Level::eCritical, Args...>> fl, [[maybe_unused]] Args &&... args)
    {
        if constexpr (is_compiled_level(Level::eCritical)) { this->log<Style, Args...>(Level::eCritical, fl, std::forward<Args>(args)...); }
    }
private:
    struct Impl;
    explicit Logger(std::shared_ptr<Impl> impl_sp) noexcept : m_impl_sp(std::move(impl_sp)) {}
private:
    std::shared_ptr<Impl> m_impl_sp {};
};

[[nodiscard]] LCF_LOG_API std::expected<Logger, std::error_code> make_logger(const LogOptions & options = {}) noexcept;
[[nodiscard]] LCF_LOG_API StorageRequirements get_storage_requirements(const LogOptions & options) noexcept;

} // namespace lcf::log
