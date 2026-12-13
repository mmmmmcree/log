#include <log/sinks.h>

#include "internal/runtime_config.h"
#include "platform/platform.h"

#include <atomic>
#include <memory_resource>
#include <mutex>
#include <utility>

namespace lcf::log {

namespace {

constexpr platform::ConsoleStream to_platform_stream(ConsoleTarget target) noexcept;
Theme resolve_theme(const ConsoleSinkOptions & options);
FormatOptions resolve_format(const ConsoleSinkOptions & options);

} // namespace

namespace details {

struct ConsoleSinkImpl final : SinkBase
{
public:
    ConsoleSinkImpl(const ConsoleSinkOptions & options, std::size_t max_message_bytes, std::size_t max_line_bytes, std::pmr::memory_resource & resource) :
        m_resource(resource),
        m_filter(options.getLevel()),
        m_stream(to_platform_stream(options.getTarget())),
        m_buffers(resolve_format(options), max_message_bytes, max_line_bytes, resource),
        m_theme(resolve_theme(options), resource),
        m_color_mode(std::to_underlying(options.getColorMode()))
    {
        this->updateColorStateLocked();
    }
public:
    void write(const Record & record) override
    {
        if (not m_filter.shouldLog(record.m_level)) { return; }
        std::scoped_lock lock {m_mutex};
        const bool use_color = m_color_enabled.load(std::memory_order_relaxed);
        const std::string_view line = use_color ? m_buffers.formatAnsi(record, m_theme) : m_buffers.formatPlain(record);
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
        std::pmr::polymorphic_allocator<ConsoleSinkImpl> alloc {&m_resource};
        alloc.delete_object(this);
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
    void setFormat(const FormatOptions & format)
    {
        std::scoped_lock lock {m_mutex};
        m_buffers.setFormat(format, m_resource);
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

StorageRequirements SinkAccess::console_storage_requirements(const ConsoleSinkOptions & options, std::size_t max_message_bytes, std::size_t max_line_bytes) noexcept
{
    StorageRequirements req {};
    req += StorageRequirements::for_type<ConsoleSinkImpl>();
    req += SinkFormatBuffers::storage_requirements(resolve_format(options), max_message_bytes, max_line_bytes);
    req += PmrTheme::storage_requirements(resolve_theme(options));
    return req;
}

ConsoleSink SinkAccess::make_console_pmr(const ConsoleSinkOptions & options, std::size_t max_message_bytes, std::size_t max_line_bytes, std::pmr::memory_resource & resource)
{
    std::pmr::polymorphic_allocator<ConsoleSinkImpl> alloc {&resource};
    return ConsoleSink {SharedHandle<ConsoleSinkImpl>::adopt(
        alloc.new_object<ConsoleSinkImpl>(options, max_message_bytes, max_line_bytes, resource))};
}

} // namespace details

void SharedHandleTraits<details::ConsoleSinkImpl>::addRef(details::ConsoleSinkImpl * ptr) noexcept
{
    if (ptr) { ptr->addRef(); }
}

void SharedHandleTraits<details::ConsoleSinkImpl>::release(details::ConsoleSinkImpl * ptr) noexcept
{
    if (ptr) { ptr->release(); }
}

AnySink ConsoleSink::toAnySink() const noexcept { return AnySink {SharedHandle<details::SinkBase>::retain(m_impl.get())}; }
void ConsoleSink::write(const Record & record) { if (m_impl) { m_impl->write(record); } }
void ConsoleSink::flush() { if (m_impl) { m_impl->flush(); } }
void ConsoleSink::setLevel(Level level) noexcept { if (m_impl) { m_impl->setLevel(level); } }
Level ConsoleSink::getLevel() const noexcept { return m_impl ? m_impl->getLevel() : Level::eOff; }
bool ConsoleSink::shouldLog(Level level) const noexcept { return m_impl and m_impl->shouldLog(level); }
void ConsoleSink::setTheme(Theme theme) { if (m_impl) { m_impl->setTheme(theme); } }
Theme ConsoleSink::getTheme() const { return m_impl ? m_impl->getTheme() : Theme::make_default(); }
void ConsoleSink::setFormat(FormatOptions format) { if (m_impl) { m_impl->setFormat(format); } }
FormatOptions ConsoleSink::getFormat() const { return m_impl ? m_impl->getFormat() : FormatOptions::make_default(); }
void ConsoleSink::setColorMode(ColorMode mode) { if (m_impl) { m_impl->setColorMode(mode); } }
ColorMode ConsoleSink::getColorMode() const noexcept { return m_impl ? m_impl->getColorMode() : ColorMode::eNever; }
bool ConsoleSink::isColorEnabled() const noexcept { return m_impl and m_impl->isColorEnabled(); }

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
