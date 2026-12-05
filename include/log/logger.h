#pragma once

#include <log/config/macros.h>
#include <log/declarations/concepts.h>
#include <log/declarations/enums.h>
#include <log/declarations/structs.h>
#include <log/export.h>
#include <log/options.h>
#include <log/sink.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <format>
#include <memory>
#include <source_location>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <type_traits>
#include <utility>
#include <vector>

LCF_LOG_EXPORT
namespace lcf::log {

class Logger
{
    friend class LogOptions;
public:
    LCF_LOG_API static std::expected<Logger, std::error_code> create(LogOptions options);
public:
    LCF_LOG_API ~Logger() noexcept;
    LCF_LOG_API explicit Logger(std::string name, std::vector<std::shared_ptr<Sink>> sinks = {});
    Logger(const Logger &) = default;
    Logger(Logger &&) noexcept = default;
    Logger & operator=(const Logger &) = default;
    Logger & operator=(Logger &&) noexcept = default;
public:
    LCF_LOG_API std::string_view getName() const noexcept;
    LCF_LOG_API void setLevel(Level level) noexcept;
    LCF_LOG_API Level getLevel() const noexcept;
    LCF_LOG_API bool shouldLog(Level level) const noexcept;
    LCF_LOG_API DispatchMode getDispatchMode() const noexcept;
    LCF_LOG_API std::shared_ptr<ConsoleSink> getConsoleSink() const noexcept;

    LCF_LOG_API void addSink(std::shared_ptr<Sink> sink_sp);
    LCF_LOG_API void clearSinks();
    LCF_LOG_API void flush() noexcept;

    // External-thread / async-service driving interface (Logger never owns or spawns threads).
    LCF_LOG_API void setWakeTarget(AnyWakeableRef wake_target) noexcept;
    template <wakeable_c Target>
    requires (not std::same_as<std::remove_cv_t<Target>, AnyWakeableRef>) and (not std::is_const_v<Target>)
    void setWakeTarget(Target & wake_target) noexcept { this->setWakeTarget(AnyWakeableRef {wake_target}); }

    LCF_LOG_API StepReport driveOne() noexcept;
    LCF_LOG_API StepReport driveBatch(std::size_t max_count) noexcept;
    LCF_LOG_API StepReport drainAll() noexcept;
    LCF_LOG_API void requestStop() noexcept;
    LCF_LOG_API bool isStopRequested() const noexcept;
    LCF_LOG_API bool isStopped() const noexcept;
    LCF_LOG_API bool isIdle() const noexcept;
    LCF_LOG_API bool hasPending() const noexcept;
    LCF_LOG_API bool canWait() const noexcept;
    LCF_LOG_API std::size_t getPendingCount() const noexcept;
    LCF_LOG_API std::uint64_t getDroppedCount() const noexcept;

    // Type-erased core entry points implemented in logger.cpp.
    LCF_LOG_API void logVFormat(
        Level level,
        std::source_location location,
        std::string_view format_str,
        std::format_args args,
        TextStyle style = TextStyle::eDefault,
        std::span<const Rgb> custom_palette = {});

    LCF_LOG_API void logRaw(
        Level level,
        std::source_location location,
        std::string_view message,
        TextStyle style = TextStyle::eDefault,
        std::span<const Rgb> custom_palette = {});
public:
    template <auto Style = TextStyle::eDefault, typename... Args>
    requires color_style_c<decltype(Style)>
    void log(Level level, std::type_identity_t<FormatLocation<Args...>> fl, Args &&... args)
    {
        if (not is_compiled_level(level) or not this->shouldLog(level)) { return; }
        if constexpr (std::same_as<std::remove_cv_t<decltype(Style)>, TextStyle>) {
            this->logVFormat(level, fl.m_location, fl.m_format.get(), std::make_format_args(args...), Style, {});
        } else if constexpr (std::same_as<std::remove_cv_t<decltype(Style)>, Rgb>) {
            static constexpr std::array<Rgb, 1> k_single {Style};
            this->logVFormat(level, fl.m_location, fl.m_format.get(), std::make_format_args(args...), TextStyle::eDefault, k_single);
        } else {
            static constexpr auto k_stops = Style;
            this->logVFormat(level, fl.m_location, fl.m_format.get(), std::make_format_args(args...), TextStyle::eDefault, k_stops);
        }
    }

    template <auto Style = TextStyle::eDefault, typename... Args>
    requires color_style_c<decltype(Style)>
    constexpr void trace(
        [[maybe_unused]] std::type_identity_t<ActiveFormatLocation<Level::eTrace, Args...>> fl,
        [[maybe_unused]] Args &&... args)
    {
        if constexpr (is_compiled_level(Level::eTrace)) {
            this->log<Style, Args...>(Level::eTrace, fl, std::forward<Args>(args)...);
        }
    }

    template <auto Style = TextStyle::eDefault, typename... Args>
    requires color_style_c<decltype(Style)>
    constexpr void debug(
        [[maybe_unused]] std::type_identity_t<ActiveFormatLocation<Level::eDebug, Args...>> fl,
        [[maybe_unused]] Args &&... args)
    {
        if constexpr (is_compiled_level(Level::eDebug)) {
            this->log<Style, Args...>(Level::eDebug, fl, std::forward<Args>(args)...);
        }
    }

    template <auto Style = TextStyle::eDefault, typename... Args>
    requires color_style_c<decltype(Style)>
    constexpr void info(
        [[maybe_unused]] std::type_identity_t<ActiveFormatLocation<Level::eInfo, Args...>> fl,
        [[maybe_unused]] Args &&... args)
    {
        if constexpr (is_compiled_level(Level::eInfo)) {
            this->log<Style, Args...>(Level::eInfo, fl, std::forward<Args>(args)...);
        }
    }

    template <auto Style = TextStyle::eDefault, typename... Args>
    requires color_style_c<decltype(Style)>
    constexpr void warn(
        [[maybe_unused]] std::type_identity_t<ActiveFormatLocation<Level::eWarn, Args...>> fl,
        [[maybe_unused]] Args &&... args)
    {
        if constexpr (is_compiled_level(Level::eWarn)) {
            this->log<Style, Args...>(Level::eWarn, fl, std::forward<Args>(args)...);
        }
    }

    template <auto Style = TextStyle::eDefault, typename... Args>
    requires color_style_c<decltype(Style)>
    constexpr void error(
        [[maybe_unused]] std::type_identity_t<ActiveFormatLocation<Level::eError, Args...>> fl,
        [[maybe_unused]] Args &&... args)
    {
        if constexpr (is_compiled_level(Level::eError)) {
            this->log<Style, Args...>(Level::eError, fl, std::forward<Args>(args)...);
        }
    }

    template <auto Style = TextStyle::eDefault, typename... Args>
    requires color_style_c<decltype(Style)>
    constexpr void critical(
        [[maybe_unused]] std::type_identity_t<ActiveFormatLocation<Level::eCritical, Args...>> fl,
        [[maybe_unused]] Args &&... args)
    {
        if constexpr (is_compiled_level(Level::eCritical)) {
            this->log<Style, Args...>(Level::eCritical, fl, std::forward<Args>(args)...);
        }
    }
private:
    struct Impl;
    explicit Logger(std::shared_ptr<Impl> impl_sp) noexcept : m_impl_sp(std::move(impl_sp)) {}
private:
    std::shared_ptr<Impl> m_impl_sp;
};

} // namespace lcf::log
