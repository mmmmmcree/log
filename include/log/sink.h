#pragma once

#include <log/color.h>
#include <log/config/macros.h>
#include <log/declarations/enums.h>
#include <log/declarations/structs.h>
#include <log/export.h>
#include <log/format.h>

#include <atomic>
#include <cstdint>
#include <expected>
#include <functional>
#include <memory>
#include <memory_resource>
#include <string>
#include <system_error>
#include <utility>

LCF_LOG_EXPORT
namespace lcf::log {

class Sink
{
public:
    LCF_LOG_API virtual ~Sink();
    Sink(const Sink &) = delete;
    Sink(Sink &&) = delete;
    Sink & operator=(const Sink &) = delete;
    Sink & operator=(Sink &&) = delete;
public:
    virtual void write(const Record & record) = 0;
    virtual void flush() = 0;
    LCF_LOG_API void setLevel(Level level) noexcept;
public:
    LCF_LOG_API Level getLevel() const noexcept;
    LCF_LOG_API bool shouldLog(Level level) const noexcept;
protected:
    Sink() noexcept = default;
private:
    std::atomic<std::uint8_t> m_min_level {static_cast<std::uint8_t>(Level::eTrace)};
};

class ConsoleSinkOptions
{
public:
    ~ConsoleSinkOptions() noexcept = default;
    ConsoleSinkOptions() = default;
    ConsoleSinkOptions(const ConsoleSinkOptions &) = default;
    ConsoleSinkOptions(ConsoleSinkOptions &&) noexcept = default;
    ConsoleSinkOptions & operator=(const ConsoleSinkOptions &) = default;
    ConsoleSinkOptions & operator=(ConsoleSinkOptions &&) noexcept = default;
public:
    ConsoleSinkOptions & setTarget(ConsoleTarget target) noexcept { m_target = target; return *this; }
    ConsoleSinkOptions & setColorMode(ColorMode mode) noexcept { m_color_mode = mode; return *this; }
    ConsoleSinkOptions & setTheme(Theme theme)
    {
        m_theme = std::move(theme);
        m_has_custom_theme = true;
        return *this;
    }
    ConsoleSinkOptions & setFormat(FormatOptions format)
    {
        m_format = std::move(format);
        m_has_custom_format = true;
        return *this;
    }
    FormatOptions & format() noexcept
    {
        m_has_custom_format = true;
        return m_format;
    }
    ConsoleSinkOptions & setLevel(Level level) noexcept { m_level = level; return *this; }
    ConsoleSinkOptions & setShowTimestamp(bool show)
    {
        m_format.setSectionEnabled(SectionKind::eTimestamp, show);
        m_has_custom_format = true;
        return *this;
    }
    ConsoleSinkOptions & setShowLoggerName(bool show)
    {
        m_format.setSectionEnabled(SectionKind::eLoggerName, show);
        m_has_custom_format = true;
        return *this;
    }
    ConsoleSinkOptions & setShowLevel(bool show)
    {
        m_format.setSectionEnabled(SectionKind::eLevel, show);
        m_has_custom_format = true;
        return *this;
    }
    ConsoleSinkOptions & setShowSourceLocation(bool show)
    {
        m_format.setSectionEnabled(SectionKind::eSourceLocation, show);
        m_has_custom_format = true;
        return *this;
    }
    ConsoleSinkOptions & setShowThreadId(bool show)
    {
        m_format.setSectionEnabled(SectionKind::eThreadId, show);
        m_has_custom_format = true;
        return *this;
    }
public:
    ConsoleTarget getTarget() const noexcept { return m_target; }
    ColorMode getColorMode() const noexcept { return m_color_mode; }
    const Theme & getTheme() const noexcept { return m_theme; }
    const FormatOptions & getFormat() const noexcept { return m_format; }
    bool hasCustomTheme() const noexcept { return m_has_custom_theme; }
    bool hasCustomFormat() const noexcept { return m_has_custom_format; }
    Level getLevel() const noexcept { return m_level; }
    bool showsTimestamp() const noexcept { return m_format.isSectionEnabled(SectionKind::eTimestamp); }
    bool showsLoggerName() const noexcept { return m_format.isSectionEnabled(SectionKind::eLoggerName); }
    bool showsLevel() const noexcept { return m_format.isSectionEnabled(SectionKind::eLevel); }
    bool showsSourceLocation() const noexcept { return m_format.isSectionEnabled(SectionKind::eSourceLocation); }
    bool showsThreadId() const noexcept { return m_format.isSectionEnabled(SectionKind::eThreadId); }
private:
    ConsoleTarget m_target = ConsoleTarget::eStdout;
    ColorMode m_color_mode = ColorMode::eAuto;
    Theme m_theme = Theme::make_default();
    FormatOptions m_format = FormatOptions::make_default();
    Level m_level = Level::eTrace;
    bool m_has_custom_theme = false;
    bool m_has_custom_format = false;
};

class ConsoleSink : public Sink
{
public:
    ~ConsoleSink() override = default;
public:
    virtual void setTheme(Theme theme) = 0;
    virtual Theme getTheme() const = 0;
    virtual void setFormat(FormatOptions format) = 0;
    virtual FormatOptions getFormat() const = 0;
    virtual void setColorMode(ColorMode mode) = 0;
    virtual ColorMode getColorMode() const noexcept = 0;
    virtual bool isColorEnabled() const noexcept = 0;
};

class FileSinkOptions
{
public:
    ~FileSinkOptions() noexcept = default;
    FileSinkOptions() = default;
    explicit FileSinkOptions(std::string path) : m_path(std::move(path)) {}
    FileSinkOptions(const FileSinkOptions &) = default;
    FileSinkOptions(FileSinkOptions &&) noexcept = default;
    FileSinkOptions & operator=(const FileSinkOptions &) = default;
    FileSinkOptions & operator=(FileSinkOptions &&) noexcept = default;
public:
    FileSinkOptions & setPath(std::string path) { m_path = std::move(path); return *this; }
    FileSinkOptions & setLevel(Level level) noexcept { m_level = level; return *this; }
    FileSinkOptions & setTruncate(bool truncate) noexcept { m_truncate = truncate; return *this; }
    FileSinkOptions & setFlushOnWrite(bool flush_on_write) noexcept { m_flush_on_write = flush_on_write; return *this; }
    FileSinkOptions & setFormat(FormatOptions format)
    {
        m_format = std::move(format);
        m_has_custom_format = true;
        return *this;
    }
    FormatOptions & format() noexcept
    {
        m_has_custom_format = true;
        return m_format;
    }
    FileSinkOptions & setShowTimestamp(bool show)
    {
        m_format.setSectionEnabled(SectionKind::eTimestamp, show);
        m_has_custom_format = true;
        return *this;
    }
    FileSinkOptions & setShowLoggerName(bool show)
    {
        m_format.setSectionEnabled(SectionKind::eLoggerName, show);
        m_has_custom_format = true;
        return *this;
    }
    FileSinkOptions & setShowLevel(bool show)
    {
        m_format.setSectionEnabled(SectionKind::eLevel, show);
        m_has_custom_format = true;
        return *this;
    }
    FileSinkOptions & setShowSourceLocation(bool show)
    {
        m_format.setSectionEnabled(SectionKind::eSourceLocation, show);
        m_has_custom_format = true;
        return *this;
    }
    FileSinkOptions & setShowThreadId(bool show)
    {
        m_format.setSectionEnabled(SectionKind::eThreadId, show);
        m_has_custom_format = true;
        return *this;
    }
public:
    const std::string & getPath() const noexcept { return m_path; }
    Level getLevel() const noexcept { return m_level; }
    bool isTruncate() const noexcept { return m_truncate; }
    bool flushesOnWrite() const noexcept { return m_flush_on_write; }
    const FormatOptions & getFormat() const noexcept { return m_format; }
    bool hasCustomFormat() const noexcept { return m_has_custom_format; }
    bool showsTimestamp() const noexcept { return m_format.isSectionEnabled(SectionKind::eTimestamp); }
    bool showsLoggerName() const noexcept { return m_format.isSectionEnabled(SectionKind::eLoggerName); }
    bool showsLevel() const noexcept { return m_format.isSectionEnabled(SectionKind::eLevel); }
    bool showsSourceLocation() const noexcept { return m_format.isSectionEnabled(SectionKind::eSourceLocation); }
    bool showsThreadId() const noexcept { return m_format.isSectionEnabled(SectionKind::eThreadId); }
private:
    std::string m_path {};
    Level m_level = Level::eTrace;
    bool m_truncate = false;
    bool m_flush_on_write = false;
    FormatOptions m_format = FormatOptions::make_default_file();
    bool m_has_custom_format = false;
};

LCF_LOG_API std::shared_ptr<ConsoleSink> make_console_sink(
    ConsoleSinkOptions options = {},
    std::pmr::memory_resource * resource_p = nullptr);

LCF_LOG_API std::expected<std::shared_ptr<Sink>, std::error_code> try_make_file_sink(
    FileSinkOptions options,
    std::pmr::memory_resource * resource_p = nullptr);

LCF_LOG_API std::shared_ptr<Sink> make_callback_sink(
    std::function<void(const Record &)> callback,
    std::pmr::memory_resource * resource_p = nullptr);

} // namespace lcf::log
