#pragma once

#include <log/AnySink.h>
#include <log/Theme.h>
#include <log/config/macros.h>
#include <log/declarations/concepts.h>
#include <log/declarations/enums.h>
#include <log/declarations/structs.h>
#include <log/export.h>
#include <log/options.h>

#include <expected>
#include <functional>
#include <memory>
#include <memory_resource>
#include <string_view>
#include <system_error>
#include <utility>

LCF_LOG_EXPORT
namespace lcf::log {

namespace details { struct SinkAccess; }

class ConsoleSink
{
    friend struct details::SinkAccess;
public:
    LCF_LOG_API ~ConsoleSink() noexcept;
    ConsoleSink() noexcept = default;
    ConsoleSink(const ConsoleSink &) noexcept = default;
    ConsoleSink(ConsoleSink &&) noexcept = default;
    ConsoleSink & operator=(const ConsoleSink &) noexcept = default;
    ConsoleSink & operator=(ConsoleSink &&) noexcept = default;
public:
    [[nodiscard]] explicit operator bool() const noexcept { return m_impl_sp != nullptr; }
    [[nodiscard]] LCF_LOG_API AnySink toAnySink() const noexcept;
    LCF_LOG_API void write(const Record & record);
    LCF_LOG_API void flush();
    LCF_LOG_API void setLevel(Level level) noexcept;
    [[nodiscard]] LCF_LOG_API Level getLevel() const noexcept;
    [[nodiscard]] LCF_LOG_API bool shouldLog(Level level) const noexcept;
    LCF_LOG_API void setTheme(Theme theme);
    [[nodiscard]] LCF_LOG_API Theme getTheme() const;
    LCF_LOG_API void setFormat(FormatOptions format);
    [[nodiscard]] LCF_LOG_API FormatOptions getFormat() const;
    LCF_LOG_API void setColorMode(ColorMode mode);
    [[nodiscard]] LCF_LOG_API ColorMode getColorMode() const noexcept;
    [[nodiscard]] LCF_LOG_API bool isColorEnabled() const noexcept;
private:
    struct Impl;
    explicit ConsoleSink(std::shared_ptr<Impl> impl_sp) noexcept : m_impl_sp(std::move(impl_sp)) {}
private:
    std::shared_ptr<Impl> m_impl_sp;
};

class FileSink
{
    friend struct details::SinkAccess;
public:
    LCF_LOG_API ~FileSink() noexcept;
    FileSink() noexcept = default;
    FileSink(const FileSink &) noexcept = default;
    FileSink(FileSink &&) noexcept = default;
    FileSink & operator=(const FileSink &) noexcept = default;
    FileSink & operator=(FileSink &&) noexcept = default;
public:
    [[nodiscard]] explicit operator bool() const noexcept { return m_impl_sp != nullptr; }
    [[nodiscard]] LCF_LOG_API AnySink toAnySink() const noexcept;
    LCF_LOG_API void write(const Record & record);
    LCF_LOG_API void flush();
    LCF_LOG_API void setLevel(Level level) noexcept;
    [[nodiscard]] LCF_LOG_API Level getLevel() const noexcept;
    [[nodiscard]] LCF_LOG_API bool shouldLog(Level level) const noexcept;
    [[nodiscard]] LCF_LOG_API std::string_view getPath() const noexcept;
    LCF_LOG_API void setFormat(FormatOptions format);
    [[nodiscard]] LCF_LOG_API FormatOptions getFormat() const;
    LCF_LOG_API void setFlushLevel(Level level) noexcept;
    [[nodiscard]] LCF_LOG_API Level getFlushLevel() const noexcept;
    LCF_LOG_API void setFlushOnWrite(bool flush_on_write) noexcept;
    [[nodiscard]] LCF_LOG_API bool isFlushingOnWrite() const noexcept;
private:
    struct Impl;
    explicit FileSink(std::shared_ptr<Impl> impl_sp) noexcept : m_impl_sp(std::move(impl_sp)) {}
private:
    std::shared_ptr<Impl> m_impl_sp;
};

class CallbackSink
{
    friend struct details::SinkAccess;
public:
    LCF_LOG_API ~CallbackSink() noexcept;
    CallbackSink() noexcept = default;
    CallbackSink(const CallbackSink &) noexcept = default;
    CallbackSink(CallbackSink &&) noexcept = default;
    CallbackSink & operator=(const CallbackSink &) noexcept = default;
    CallbackSink & operator=(CallbackSink &&) noexcept = default;
public:
    [[nodiscard]] explicit operator bool() const noexcept { return m_impl_sp != nullptr; }
    [[nodiscard]] LCF_LOG_API AnySink toAnySink() const noexcept;
    LCF_LOG_API void write(const Record & record);
    LCF_LOG_API void flush();
    LCF_LOG_API void setLevel(Level level) noexcept;
    [[nodiscard]] LCF_LOG_API Level getLevel() const noexcept;
    [[nodiscard]] LCF_LOG_API bool shouldLog(Level level) const noexcept;
private:
    struct Impl;
    explicit CallbackSink(std::shared_ptr<Impl> impl_sp) noexcept : m_impl_sp(std::move(impl_sp)) {}
private:
    std::shared_ptr<Impl> m_impl_sp;
};

static_assert(sink_c<ConsoleSink>);
static_assert(sink_c<FileSink>);
static_assert(sink_c<CallbackSink>);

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
