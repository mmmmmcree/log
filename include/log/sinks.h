#pragma once

#include <log/AnySink.h>
#include <log/Theme.h>
#include <log/config/macros.h>
#include <log/declarations/concepts.h>
#include <log/declarations/enums.h>
#include <log/declarations/structs.h>
#include <log/export.h>
#include <log/options.h>
#include <log/utils/handle.h>

#include <expected>
#include <functional>
#include <memory_resource>
#include <string_view>
#include <system_error>
#include <utility>

LCF_LOG_EXPORT
namespace lcf::log::details {

struct ConsoleSinkImpl;
struct FileSinkImpl;
struct CallbackSinkImpl;
struct LoggerImpl;

} // namespace lcf::log::details

LCF_LOG_EXPORT
namespace lcf::log::utils {

template <>
struct shared_handle_traits<log::details::ConsoleSinkImpl *>
{
    LCF_LOG_API static void retain(log::details::ConsoleSinkImpl * impl_p) noexcept;
    LCF_LOG_API static void release(log::details::ConsoleSinkImpl * impl_p) noexcept;
};

template <>
struct shared_handle_traits<log::details::FileSinkImpl *>
{
    LCF_LOG_API static void retain(log::details::FileSinkImpl * impl_p) noexcept;
    LCF_LOG_API static void release(log::details::FileSinkImpl * impl_p) noexcept;
};

template <>
struct shared_handle_traits<log::details::CallbackSinkImpl *>
{
    LCF_LOG_API static void retain(log::details::CallbackSinkImpl * impl_p) noexcept;
    LCF_LOG_API static void release(log::details::CallbackSinkImpl * impl_p) noexcept;
};

} // namespace lcf::log::utils

LCF_LOG_EXPORT
namespace lcf::log {

class ConsoleSink;
class FileSink;
class CallbackSink;

[[nodiscard]] LCF_LOG_API std::expected<ConsoleSink, std::error_code> make_console_sink(
    const ConsoleSinkOptions & options = {},
    std::pmr::memory_resource & resource = *std::pmr::get_default_resource()) noexcept;
[[nodiscard]] LCF_LOG_API std::expected<FileSink, std::error_code> make_file_sink(
    const FileSinkOptions & options,
    std::pmr::memory_resource & resource = *std::pmr::get_default_resource()) noexcept;
[[nodiscard]] LCF_LOG_API std::expected<CallbackSink, std::error_code> make_callback_sink(
    std::function<void(const Record &)> callback,
    std::pmr::memory_resource & resource = *std::pmr::get_default_resource()) noexcept;

class ConsoleSink
{
    friend struct details::LoggerImpl;
    friend LCF_LOG_API std::expected<ConsoleSink, std::error_code> make_console_sink(
        const ConsoleSinkOptions & options, std::pmr::memory_resource & resource) noexcept;
public:
    ~ConsoleSink() noexcept = default;
    ConsoleSink() noexcept = default;
    ConsoleSink(const ConsoleSink &) noexcept = default;
    ConsoleSink(ConsoleSink &&) noexcept = default;
    ConsoleSink & operator=(const ConsoleSink &) noexcept = default;
    ConsoleSink & operator=(ConsoleSink &&) noexcept = default;
    explicit operator bool() const noexcept { return static_cast<bool>(m_impl_sh); }
    bool operator==(const ConsoleSink &) const noexcept = default;
public:
    LCF_LOG_API AnySink toAnySink() const noexcept;
    LCF_LOG_API void write(const Record & record);
    LCF_LOG_API void flush();
    LCF_LOG_API void setLevel(Level level) noexcept;
    LCF_LOG_API Level getLevel() const noexcept;
    LCF_LOG_API bool shouldLog(Level level) const noexcept;
    LCF_LOG_API void setTheme(Theme theme);
    LCF_LOG_API Theme copyTheme() const;
    LCF_LOG_API void setFormat(FormatOptions format_options);
    LCF_LOG_API FormatOptions copyFormat() const;
    LCF_LOG_API void setColorMode(ColorMode mode) noexcept;
    LCF_LOG_API ColorMode getColorMode() const noexcept;
    LCF_LOG_API bool isColorEnabled() const noexcept;
private:
    explicit ConsoleSink(utils::SharedHandle<details::ConsoleSinkImpl *> impl_sh) noexcept : m_impl_sh(std::move(impl_sh)) {}
private:
    utils::SharedHandle<details::ConsoleSinkImpl *> m_impl_sh {};
};

class FileSink
{
    friend struct details::LoggerImpl;
    friend LCF_LOG_API std::expected<FileSink, std::error_code> make_file_sink(
        const FileSinkOptions & options, std::pmr::memory_resource & resource) noexcept;
public:
    ~FileSink() noexcept = default;
    FileSink() noexcept = default;
    FileSink(const FileSink &) noexcept = default;
    FileSink(FileSink &&) noexcept = default;
    FileSink & operator=(const FileSink &) noexcept = default;
    FileSink & operator=(FileSink &&) noexcept = default;
    explicit operator bool() const noexcept { return static_cast<bool>(m_impl_sh); }
    bool operator==(const FileSink &) const noexcept = default;
public:
    LCF_LOG_API AnySink toAnySink() const noexcept;
    LCF_LOG_API void write(const Record & record);
    LCF_LOG_API void flush();
    LCF_LOG_API void setLevel(Level level) noexcept;
    LCF_LOG_API Level getLevel() const noexcept;
    LCF_LOG_API bool shouldLog(Level level) const noexcept;
    LCF_LOG_API std::string_view getPath() const noexcept;
    LCF_LOG_API void setFormat(FormatOptions format_options);
    LCF_LOG_API FormatOptions copyFormat() const;
    // Logger's flush level acts as a floor across sinks; Logger::setFlushLevel updates attached file sinks.
    LCF_LOG_API void setFlushLevel(Level level) noexcept;
    LCF_LOG_API Level getFlushLevel() const noexcept;
    LCF_LOG_API void setFlushOnWrite(bool flush_on_write) noexcept;
    LCF_LOG_API bool isFlushingOnWrite() const noexcept;
private:
    explicit FileSink(utils::SharedHandle<details::FileSinkImpl *> impl_sh) noexcept : m_impl_sh(std::move(impl_sh)) {}
private:
    utils::SharedHandle<details::FileSinkImpl *> m_impl_sh {};
};

class CallbackSink
{
    friend LCF_LOG_API std::expected<CallbackSink, std::error_code> make_callback_sink(
        std::function<void(const Record &)> callback, std::pmr::memory_resource & resource) noexcept;
public:
    ~CallbackSink() noexcept = default;
    CallbackSink() noexcept = default;
    CallbackSink(const CallbackSink &) noexcept = default;
    CallbackSink(CallbackSink &&) noexcept = default;
    CallbackSink & operator=(const CallbackSink &) noexcept = default;
    CallbackSink & operator=(CallbackSink &&) noexcept = default;
    explicit operator bool() const noexcept { return static_cast<bool>(m_impl_sh); }
    bool operator==(const CallbackSink &) const noexcept = default;
public:
    LCF_LOG_API AnySink toAnySink() const noexcept;
    LCF_LOG_API void write(const Record & record);
    LCF_LOG_API void flush();
    LCF_LOG_API void setLevel(Level level) noexcept;
    LCF_LOG_API Level getLevel() const noexcept;
    LCF_LOG_API bool shouldLog(Level level) const noexcept;
private:
    explicit CallbackSink(utils::SharedHandle<details::CallbackSinkImpl *> impl_sh) noexcept : m_impl_sh(std::move(impl_sh)) {}
private:
    utils::SharedHandle<details::CallbackSinkImpl *> m_impl_sh {};
};

static_assert(sink_c<ConsoleSink>);
static_assert(sink_c<FileSink>);
static_assert(sink_c<CallbackSink>);
static_assert(sizeof(ConsoleSink) == sizeof(void *));
static_assert(sizeof(FileSink) == sizeof(void *));
static_assert(sizeof(CallbackSink) == sizeof(void *));

} // namespace lcf::log
