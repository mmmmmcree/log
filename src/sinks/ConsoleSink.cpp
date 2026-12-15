#include <log/sinks.h>
#include <log/utils/storage.h>

#include "internal/runtime_config.h"
#include "platform/platform.h"

#include <atomic>
#include <memory>
#include <memory_resource>
#include <mutex>
#include <utility>

namespace lcf::log {

namespace {

constexpr platform::ConsoleStream to_platform_stream(ConsoleTarget target) noexcept;
Theme resolve_theme(const ConsoleSinkOptions & console_options);
FormatOptions resolve_format(const ConsoleSinkOptions & console_options);

} // namespace

namespace details {

struct ConsoleSinkImpl final : SinkBase
{
public:
    ConsoleSinkImpl(const ConsoleSinkOptions & console_options, std::size_t max_message_bytes, std::size_t max_line_bytes, std::pmr::memory_resource & resource) :
        m_resource(resource),
        m_filter(console_options.getLevel()),
        m_stream(to_platform_stream(console_options.getTarget())),
        m_buffers(resolve_format(console_options), max_message_bytes, max_line_bytes, resource),
        m_theme(resolve_theme(console_options), resource),
        m_color_mode(std::to_underlying(console_options.getColorMode()))
    {
        this->updateColorStateLocked();
    }
public:
    void write(const Record & record) override
    {
        if (not m_filter.shouldLog(record.m_level)) { return; }
        std::scoped_lock lock {m_mutex};
        const bool use_color = m_color_enabled.load(std::memory_order_relaxed);
        std::string_view line {};
        if (use_color) { line = m_buffers.formatAnsi(record, m_theme); }
        else { line = m_buffers.formatPlain(record); }
        platform::write_console(m_stream, line, use_color);
    }
    void flush() override
    {
        std::scoped_lock lock {m_mutex};
        platform::flush_console(m_stream);
    }
    bool shouldLog(Level level) const noexcept override { return m_filter.shouldLog(level); }
    void destroySelf() noexcept override
    {
        std::pmr::polymorphic_allocator<ConsoleSinkImpl> allocator {std::addressof(m_resource)};
        allocator.delete_object(this);
    }
    void setLevel(Level level) noexcept { m_filter.setLevel(level); }
    Level getLevel() const noexcept { return m_filter.getLevel(); }
    void setTheme(const Theme & theme)
    {
        std::scoped_lock lock {m_mutex};
        m_theme = PmrTheme {theme, m_resource};
    }
    Theme getTheme() const
    {
        std::scoped_lock lock {m_mutex};
        return m_theme.toTheme();
    }
    void setFormat(const FormatOptions & format_options)
    {
        std::scoped_lock lock {m_mutex};
        m_buffers.setFormat(format_options, m_resource);
    }
    FormatOptions getFormat() const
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
    ColorMode getColorMode() const noexcept { return static_cast<ColorMode>(m_color_mode.load(std::memory_order_relaxed)); }
    bool isColorEnabled() const noexcept { return m_color_enabled.load(std::memory_order_relaxed); }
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
    std::pmr::memory_resource & m_resource;
    SinkLevelFilter m_filter;
    platform::ConsoleStream m_stream;
    SinkFormatBuffers m_buffers;
    PmrTheme m_theme;
    std::atomic<std::uint8_t> m_color_mode {std::to_underlying(ColorMode::eAuto)};
    std::atomic<bool> m_color_enabled {false};
};

template <>
StorageRequirements storage_requirements_of<ConsoleSinkImpl>(const ConsoleSinkOptions & console_options, std::size_t max_message_bytes, std::size_t max_line_bytes) noexcept
{
    return storage_requirements_of<ConsoleSinkImpl>()
        + storage_requirements_of<SinkFormatBuffers>(resolve_format(console_options), max_message_bytes, max_line_bytes)
        + storage_requirements_of<PmrTheme>(resolve_theme(console_options));
}

ConsoleSink SinkAccess::makeConsolePmr(const ConsoleSinkOptions & console_options, std::size_t max_message_bytes, std::size_t max_line_bytes, std::pmr::memory_resource & resource)
{
    std::pmr::polymorphic_allocator<ConsoleSinkImpl> allocator {std::addressof(resource)};
    return ConsoleSink {SharedHandle<ConsoleSinkImpl>::adopt(
        allocator.new_object<ConsoleSinkImpl>(console_options, max_message_bytes, max_line_bytes, resource))};
}

} // namespace details

void SharedHandleTraits<details::ConsoleSinkImpl>::addRef(details::ConsoleSinkImpl * impl_p) noexcept
{
    if (impl_p) { impl_p->addRef(); }
}

void SharedHandleTraits<details::ConsoleSinkImpl>::release(details::ConsoleSinkImpl * impl_p) noexcept
{
    if (impl_p) { impl_p->release(); }
}

AnySink ConsoleSink::toAnySink() const noexcept { return AnySink {SharedHandle<details::SinkBase>::retain(m_impl_sh.get())}; }
void ConsoleSink::write(const Record & record) { if (m_impl_sh) { m_impl_sh->write(record); } }
void ConsoleSink::flush() { if (m_impl_sh) { m_impl_sh->flush(); } }
void ConsoleSink::setLevel(Level level) noexcept { if (m_impl_sh) { m_impl_sh->setLevel(level); } }
Level ConsoleSink::getLevel() const noexcept
{
    if (not m_impl_sh) { return Level::eOff; }
    return m_impl_sh->getLevel();
}
bool ConsoleSink::shouldLog(Level level) const noexcept { return m_impl_sh and m_impl_sh->shouldLog(level); }
void ConsoleSink::setTheme(Theme theme) { if (m_impl_sh) { m_impl_sh->setTheme(theme); } }
Theme ConsoleSink::getTheme() const
{
    if (not m_impl_sh) { return Theme::make_default(); }
    return m_impl_sh->getTheme();
}
void ConsoleSink::setFormat(FormatOptions format_options) { if (m_impl_sh) { m_impl_sh->setFormat(format_options); } }
FormatOptions ConsoleSink::getFormat() const
{
    if (not m_impl_sh) { return FormatOptions::make_default(); }
    return m_impl_sh->getFormat();
}
void ConsoleSink::setColorMode(ColorMode mode) { if (m_impl_sh) { m_impl_sh->setColorMode(mode); } }
ColorMode ConsoleSink::getColorMode() const noexcept
{
    if (not m_impl_sh) { return ColorMode::eNever; }
    return m_impl_sh->getColorMode();
}
bool ConsoleSink::isColorEnabled() const noexcept { return m_impl_sh and m_impl_sh->isColorEnabled(); }

ConsoleSink make_console_sink(const ConsoleSinkOptions & options, std::pmr::memory_resource & resource)
{
    return details::SinkAccess::makeConsolePmr(options, config::k_default_max_message_bytes, config::k_default_max_line_bytes, resource);
}

template <>
StorageRequirements storage_requirements_of<ConsoleSink>(const ConsoleSinkOptions & console_options) noexcept
{
    return details::storage_requirements_of<details::ConsoleSinkImpl>(
        console_options, config::k_default_max_message_bytes, config::k_default_max_line_bytes);
}

namespace {

constexpr platform::ConsoleStream to_platform_stream(ConsoleTarget target) noexcept
{
    if (target == ConsoleTarget::eStderr) { return platform::ConsoleStream::eStderr; }
    return platform::ConsoleStream::eStdout;
}

Theme resolve_theme(const ConsoleSinkOptions & console_options)
{
    if (console_options.hasCustomTheme()) { return *console_options.getTheme(); }
    return Theme::make_default();
}

FormatOptions resolve_format(const ConsoleSinkOptions & console_options)
{
    if (console_options.hasCustomFormat()) { return *console_options.getFormat(); }
    return FormatOptions::make_default();
}

} // namespace

} // namespace lcf::log
