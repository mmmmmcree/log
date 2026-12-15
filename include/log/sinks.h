#pragma once

#include <log/AnySink.h>
#include <log/Theme.h>
#include <log/config/macros.h>
#include <log/declarations/concepts.h>
#include <log/declarations/enums.h>
#include <log/declarations/structs.h>
#include <log/export.h>
#include <log/options.h>
#include <log/utils/SharedHandle.h>

#include <expected>
#include <functional>
#include <memory_resource>
#include <string_view>
#include <system_error>
#include <utility>

LCF_LOG_EXPORT
namespace lcf::log {

namespace details {
struct ConsoleSinkImpl;
struct FileSinkImpl;
struct CallbackSinkImpl;
struct SinkAccess;
} // namespace details

template <>
struct SharedHandleTraits<details::ConsoleSinkImpl>
{
    LCF_LOG_API static void addRef(details::ConsoleSinkImpl * impl_p) noexcept;
    LCF_LOG_API static void release(details::ConsoleSinkImpl * impl_p) noexcept;
};

template <>
struct SharedHandleTraits<details::FileSinkImpl>
{
    LCF_LOG_API static void addRef(details::FileSinkImpl * impl_p) noexcept;
    LCF_LOG_API static void release(details::FileSinkImpl * impl_p) noexcept;
};

template <>
struct SharedHandleTraits<details::CallbackSinkImpl>
{
    LCF_LOG_API static void addRef(details::CallbackSinkImpl * impl_p) noexcept;
    LCF_LOG_API static void release(details::CallbackSinkImpl * impl_p) noexcept;
};

class ConsoleSink
{
    friend struct details::SinkAccess;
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
    LCF_LOG_API Theme getTheme() const;
    LCF_LOG_API void setFormat(FormatOptions format_options);
    LCF_LOG_API FormatOptions getFormat() const;
    LCF_LOG_API void setColorMode(ColorMode mode);
    LCF_LOG_API ColorMode getColorMode() const noexcept;
    LCF_LOG_API bool isColorEnabled() const noexcept;
private:
    explicit ConsoleSink(SharedHandle<details::ConsoleSinkImpl> impl_sh) noexcept : m_impl_sh(std::move(impl_sh)) {}
private:
    SharedHandle<details::ConsoleSinkImpl> m_impl_sh {};
};

class FileSink
{
    friend struct details::SinkAccess;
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
    LCF_LOG_API FormatOptions getFormat() const;
    LCF_LOG_API void setFlushLevel(Level level) noexcept;
    LCF_LOG_API Level getFlushLevel() const noexcept;
    LCF_LOG_API void setFlushOnWrite(bool flush_on_write) noexcept;
    LCF_LOG_API bool isFlushingOnWrite() const noexcept;
private:
    explicit FileSink(SharedHandle<details::FileSinkImpl> impl_sh) noexcept : m_impl_sh(std::move(impl_sh)) {}
private:
    SharedHandle<details::FileSinkImpl> m_impl_sh {};
};

class CallbackSink
{
    friend struct details::SinkAccess;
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
    explicit CallbackSink(SharedHandle<details::CallbackSinkImpl> impl_sh) noexcept : m_impl_sh(std::move(impl_sh)) {}
private:
    SharedHandle<details::CallbackSinkImpl> m_impl_sh {};
};

static_assert(sink_c<ConsoleSink>);
static_assert(sink_c<FileSink>);
static_assert(sink_c<CallbackSink>);
static_assert(sizeof(ConsoleSink) == sizeof(void *));
static_assert(sizeof(FileSink) == sizeof(void *));
static_assert(sizeof(CallbackSink) == sizeof(void *));

[[nodiscard]] LCF_LOG_API ConsoleSink make_console_sink(
    const ConsoleSinkOptions & options = {},
    std::pmr::memory_resource & resource = *std::pmr::get_default_resource());
[[nodiscard]] LCF_LOG_API std::expected<FileSink, std::error_code> make_file_sink(
    const FileSinkOptions & options,
    std::pmr::memory_resource & resource = *std::pmr::get_default_resource()) noexcept;
[[nodiscard]] LCF_LOG_API CallbackSink make_callback_sink(
    std::function<void(const Record &)> callback,
    std::pmr::memory_resource & resource = *std::pmr::get_default_resource());

} // namespace lcf::log
