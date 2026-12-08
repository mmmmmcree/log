#include <log/sinks.h>

#include "internal/runtime_config.h"
#include "platform/platform.h"

#include <atomic>
#include <memory>
#include <memory_resource>
#include <mutex>
#include <utility>

namespace lcf::log {

namespace {

[[nodiscard]] constexpr platform::ConsoleStream to_platform_stream(ConsoleTarget target) noexcept;
[[nodiscard]] Theme resolve_theme(const ConsoleSinkOptions & options);
[[nodiscard]] FormatOptions resolve_format(const ConsoleSinkOptions & options);

} // namespace

struct ConsoleSink::Impl
{
public:
    Impl(const ConsoleSinkOptions & options, std::size_t max_message_bytes, std::size_t max_line_bytes, std::pmr::memory_resource & resource) :
        m_resource_p(&resource),
        m_filter(options.getLevel()),
        m_stream(to_platform_stream(options.getTarget())),
        m_buffers(resolve_format(options), max_message_bytes, max_line_bytes, resource),
        m_theme(details::PmrTheme::from_theme(resolve_theme(options), resource)),
        m_color_mode(std::to_underlying(options.getColorMode()))
    {
        this->updateColorStateLocked();
    }
public:
    void write(const Record & record)
    {
        if (not m_filter.shouldLog(record.m_level)) { return; }
        std::scoped_lock lock {m_mutex};
        const bool use_color = m_color_enabled.load(std::memory_order_relaxed);
        const std::string_view line = use_color ? m_buffers.formatAnsi(record, m_theme) : m_buffers.formatPlain(record);
        platform::write_console(m_stream, line, use_color);
    }
    void flush()
    {
        std::scoped_lock lock {m_mutex};
        platform::flush_console(m_stream);
    }
    void setLevel(Level level) noexcept { m_filter.setLevel(level); }
    [[nodiscard]] Level getLevel() const noexcept { return m_filter.getLevel(); }
    [[nodiscard]] bool shouldLog(Level level) const noexcept { return m_filter.shouldLog(level); }
    void setTheme(const Theme & theme)
    {
        std::scoped_lock lock {m_mutex};
        m_theme = details::PmrTheme::from_theme(theme, *m_resource_p);
    }
    [[nodiscard]] Theme getTheme() const
    {
        std::scoped_lock lock {m_mutex};
        return m_theme.toTheme();
    }
    void setFormat(const FormatOptions & format)
    {
        std::scoped_lock lock {m_mutex};
        m_buffers.setFormat(format, *m_resource_p);
    }
    [[nodiscard]] FormatOptions getFormat() const
    {
        std::scoped_lock lock {m_mutex};
        return m_buffers.toFormatOptions();
    }
    void setColorMode(ColorMode mode)
    {
        std::scoped_lock lock {m_mutex};
        m_color_mode.store(std::to_underlying(mode), std::memory_order_relaxed);
        this->updateColorStateLocked();
    }
    [[nodiscard]] ColorMode getColorMode() const noexcept { return static_cast<ColorMode>(m_color_mode.load(std::memory_order_relaxed)); }
    [[nodiscard]] bool isColorEnabled() const noexcept { return m_color_enabled.load(std::memory_order_relaxed); }
private:
    void updateColorStateLocked() noexcept
    {
        bool enabled = false;
        switch (this->getColorMode()) {
            case ColorMode::eAlways: { enabled = true; } break;
            case ColorMode::eNever: { enabled = false; } break;
            case ColorMode::eAuto: { enabled = platform::probe_console(m_stream).m_supports_truecolor; } break;
        }
        m_color_enabled.store(enabled, std::memory_order_relaxed);
    }
private:
    mutable std::mutex m_mutex {};
    std::pmr::memory_resource * m_resource_p = nullptr;
    details::SinkLevelFilter m_filter;
    platform::ConsoleStream m_stream;
    details::SinkFormatBuffers m_buffers;
    details::PmrTheme m_theme;
    std::atomic<std::uint8_t> m_color_mode {std::to_underlying(ColorMode::eAuto)};
    std::atomic<bool> m_color_enabled {false};
};

ConsoleSink::~ConsoleSink() noexcept = default;
AnySink ConsoleSink::toAnySink() const noexcept { return AnySink {m_impl_sp}; }
void ConsoleSink::write(const Record & record) { if (m_impl_sp) { m_impl_sp->write(record); } }
void ConsoleSink::flush() { if (m_impl_sp) { m_impl_sp->flush(); } }
void ConsoleSink::setLevel(Level level) noexcept { if (m_impl_sp) { m_impl_sp->setLevel(level); } }
Level ConsoleSink::getLevel() const noexcept { return m_impl_sp ? m_impl_sp->getLevel() : Level::eOff; }
bool ConsoleSink::shouldLog(Level level) const noexcept { return m_impl_sp and m_impl_sp->shouldLog(level); }
void ConsoleSink::setTheme(Theme theme) { if (m_impl_sp) { m_impl_sp->setTheme(theme); } }
Theme ConsoleSink::getTheme() const { return m_impl_sp ? m_impl_sp->getTheme() : Theme::make_default(); }
void ConsoleSink::setFormat(FormatOptions format) { if (m_impl_sp) { m_impl_sp->setFormat(format); } }
FormatOptions ConsoleSink::getFormat() const { return m_impl_sp ? m_impl_sp->getFormat() : FormatOptions::make_default(); }
void ConsoleSink::setColorMode(ColorMode mode) { if (m_impl_sp) { m_impl_sp->setColorMode(mode); } }
ColorMode ConsoleSink::getColorMode() const noexcept { return m_impl_sp ? m_impl_sp->getColorMode() : ColorMode::eNever; }
bool ConsoleSink::isColorEnabled() const noexcept { return m_impl_sp and m_impl_sp->isColorEnabled(); }

namespace details {

StorageRequirements SinkAccess::console_storage_requirements(const ConsoleSinkOptions & options, std::size_t max_message_bytes, std::size_t max_line_bytes) noexcept
{
    StorageRequirements req {};
    req += storage_for_shared<ConsoleSink::Impl>();
    req += SinkFormatBuffers::storage_requirements(resolve_format(options), max_message_bytes, max_line_bytes);
    req += PmrTheme::storage_requirements(resolve_theme(options));
    return req;
}

ConsoleSink SinkAccess::make_console_pmr(const ConsoleSinkOptions & options, std::size_t max_message_bytes, std::size_t max_line_bytes, std::pmr::memory_resource & resource)
{
    std::pmr::polymorphic_allocator<ConsoleSink::Impl> alloc {&resource};
    return ConsoleSink {std::allocate_shared<ConsoleSink::Impl>(alloc, options, max_message_bytes, max_line_bytes, resource)};
}

} // namespace details

ConsoleSink make_console_sink(const ConsoleSinkOptions & options, std::pmr::memory_resource & resource)
{
    return details::SinkAccess::make_console_pmr(options, config::k_default_max_message_bytes, config::k_default_max_line_bytes, resource);
}

namespace {

constexpr platform::ConsoleStream to_platform_stream(ConsoleTarget target) noexcept
{
    return target == ConsoleTarget::eStderr ? platform::ConsoleStream::eStderr : platform::ConsoleStream::eStdout;
}

Theme resolve_theme(const ConsoleSinkOptions & options)
{
    return options.hasCustomTheme() ? *options.getTheme() : Theme::make_default();
}

FormatOptions resolve_format(const ConsoleSinkOptions & options)
{
    return options.hasCustomFormat() ? *options.getFormat() : FormatOptions::make_default();
}

} // namespace

} // namespace lcf::log
