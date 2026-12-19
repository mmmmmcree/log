#include <log/error.h>
#include <log/sinks.h>
#include <log/utils/storage.h>

#include "internal/runtime_config.h"
#include "platform/platform.h"

#include <atomic>
#include <memory>
#include <memory_resource>
#include <mutex>
#include <new>
#include <utility>

namespace lcf::log::details {

namespace {

constexpr platform::ConsoleStream to_platform_stream(ConsoleTarget target) noexcept
{
    if (target == ConsoleTarget::eStderr) { return platform::ConsoleStream::eStderr; }
    return platform::ConsoleStream::eStdout;
}

template <typename T>
const T * resolve_optional_ptr(const std::optional<T> & primary, const T * fallback_p) noexcept
{
    if (primary.has_value()) { return std::addressof(*primary); }
    return fallback_p;
}

} // namespace

struct ConsoleSinkImpl final : SinkBase
{
public:
    ConsoleSinkImpl(const ConsoleSinkOptions & console_options, const Theme * fallback_theme_p, const FormatOptions * fallback_format_p, std::size_t max_message_bytes, std::size_t max_line_bytes, std::pmr::memory_resource & resource) :
        m_resource(resource),
        m_filter(console_options.getLevel()),
        m_stream(to_platform_stream(console_options.getTarget())),
        m_buffers(resolve_optional_ptr(console_options.getFormat(), fallback_format_p), false, max_message_bytes, max_line_bytes, resource),
        m_theme(PmrTheme::from_optional(resolve_optional_ptr(console_options.getTheme(), fallback_theme_p), resource)),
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
    Theme copyTheme() const
    {
        std::scoped_lock lock {m_mutex};
        return m_theme.toTheme();
    }
    void setFormat(const FormatOptions & format_options)
    {
        std::scoped_lock lock {m_mutex};
        m_buffers.setFormat(format_options, m_resource);
    }
    FormatOptions copyFormat() const
    {
        std::scoped_lock lock {m_mutex};
        return m_buffers.toFormatOptions();
    }
    void setColorMode(ColorMode mode) noexcept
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

StorageRequirements console_sink_impl_storage_requirements(
    const ConsoleSinkOptions & console_options,
    const Theme * fallback_theme_p,
    const FormatOptions * fallback_format_p,
    std::size_t max_message_bytes,
    std::size_t max_line_bytes) noexcept
{
    const FormatOptions * effective_format_p = resolve_optional_ptr(console_options.getFormat(), fallback_format_p);
    const Theme * effective_theme_p = resolve_optional_ptr(console_options.getTheme(), fallback_theme_p);
    return utils::storage_requirements_of<ConsoleSinkImpl>()
        + sink_format_buffers_storage_requirements(effective_format_p, max_message_bytes, max_line_bytes)
        + pmr_theme_storage_requirements(effective_theme_p);
}

std::expected<utils::SharedHandle<ConsoleSinkImpl *>, std::error_code> make_console_sink_impl(
    const ConsoleSinkOptions & console_options,
    const Theme * fallback_theme_p,
    const FormatOptions * fallback_format_p,
    std::size_t max_message_bytes,
    std::size_t max_line_bytes,
    std::pmr::memory_resource & resource) noexcept
{
    try {
        std::pmr::polymorphic_allocator<ConsoleSinkImpl> allocator {std::addressof(resource)};
        return utils::SharedHandle<ConsoleSinkImpl *>::adopt(allocator.new_object<ConsoleSinkImpl>(
            console_options, fallback_theme_p, fallback_format_p, max_message_bytes, max_line_bytes, resource));
    } catch (const std::bad_alloc &) {
        return std::unexpected(make_error_code(errc::out_of_memory));
    } catch (...) {
        return std::unexpected(make_error_code(errc::unexpected_exception));
    }
}

} // namespace lcf::log::details

namespace lcf::log::utils {

void shared_handle_traits<log::details::ConsoleSinkImpl *>::retain(log::details::ConsoleSinkImpl * impl_p) noexcept
{
    if (impl_p) { impl_p->retain(); }
}

void shared_handle_traits<log::details::ConsoleSinkImpl *>::release(log::details::ConsoleSinkImpl * impl_p) noexcept
{
    if (impl_p) { impl_p->release(); }
}

namespace details {

StorageRequirements console_sink_storage_requirements(const ConsoleSinkOptions & console_options) noexcept
{
    return log::details::console_sink_impl_storage_requirements(
        console_options, nullptr, nullptr, config::k_default_max_message_bytes, config::k_default_max_line_bytes);
}

} // namespace details

} // namespace lcf::log::utils

namespace lcf::log {

AnySink ConsoleSink::toAnySink() const noexcept { return AnySink {m_impl_sh}; }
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
Theme ConsoleSink::copyTheme() const
{
    if (not m_impl_sh) { return Theme::make_default(); }
    return m_impl_sh->copyTheme();
}
void ConsoleSink::setFormat(FormatOptions format_options) { if (m_impl_sh) { m_impl_sh->setFormat(format_options); } }
FormatOptions ConsoleSink::copyFormat() const
{
    if (not m_impl_sh) { return FormatOptions::make_default(); }
    return m_impl_sh->copyFormat();
}
void ConsoleSink::setColorMode(ColorMode mode) noexcept { if (m_impl_sh) { m_impl_sh->setColorMode(mode); } }
ColorMode ConsoleSink::getColorMode() const noexcept
{
    if (not m_impl_sh) { return ColorMode::eNever; }
    return m_impl_sh->getColorMode();
}
bool ConsoleSink::isColorEnabled() const noexcept { return m_impl_sh and m_impl_sh->isColorEnabled(); }

std::expected<ConsoleSink, std::error_code> make_console_sink(const ConsoleSinkOptions & options, std::pmr::memory_resource & resource) noexcept
{
    auto expected_impl_sh = details::make_console_sink_impl(
        options, nullptr, nullptr, config::k_default_max_message_bytes, config::k_default_max_line_bytes, resource);
    if (not expected_impl_sh) { return std::unexpected(expected_impl_sh.error()); }
    return ConsoleSink {std::move(*expected_impl_sh)};
}

} // namespace lcf::log
