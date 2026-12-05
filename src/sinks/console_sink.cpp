#include <log/sink.h>

#include "internal/runtime_config.h"
#include "platform/platform.h"

#include <algorithm>
#include <atomic>
#include <memory>
#include <memory_resource>
#include <mutex>
#include <utility>

namespace lcf::log {

Sink::~Sink() = default;

void Sink::setLevel(Level level) noexcept
{
    m_min_level.store(static_cast<std::uint8_t>(level), std::memory_order_relaxed);
}

Level Sink::getLevel() const noexcept
{
    return static_cast<Level>(m_min_level.load(std::memory_order_relaxed));
}

bool Sink::shouldLog(Level level) const noexcept
{
    const Level min_level = this->getLevel();
    return level >= min_level and min_level != Level::eOff;
}

namespace {

constexpr std::size_t k_default_sink_message_bytes = 512;
constexpr std::size_t k_default_sink_line_bytes = 2048;
constexpr std::size_t k_section_extra_bytes = 256;

platform::ConsoleStream to_platform_stream(ConsoleTarget target) noexcept
{
    return target == ConsoleTarget::eStderr
        ? platform::ConsoleStream::eStderr
        : platform::ConsoleStream::eStdout;
}

class ConsoleSinkImpl final : public ConsoleSink
{
public:
    ConsoleSinkImpl(
        ConsoleSinkOptions options,
        std::size_t max_message_bytes,
        std::size_t max_line_bytes,
        std::pmr::memory_resource & resource) :
        m_resource_p(&resource),
        m_stream(to_platform_stream(options.getTarget())),
        m_format(details::PmrFormatOptions::from_options(options.getFormat(), resource)),
        m_theme(details::PmrTheme::from_theme(options.getTheme(), resource)),
        m_line_buf(std::max<std::size_t>(32, max_line_bytes), '\0', &resource),
        m_section_buf(std::max<std::size_t>(64, max_message_bytes) + k_section_extra_bytes, '\0', &resource),
        m_color_mode(static_cast<std::uint8_t>(options.getColorMode()))
    {
        this->setLevel(options.getLevel());
        this->updateColorStateLocked();
    }
public:
    void write(const Record & record) override
    {
        if (not this->shouldLog(record.m_level)) { return; }

        std::scoped_lock lock {m_mutex};
        const bool use_color = m_color_enabled.load(std::memory_order_relaxed);
        const std::string_view line = use_color
            ? details::format_record_ansi_into(record, m_format, m_theme, m_line_buf, m_section_buf)
            : details::format_record_plain_into(record, m_format, m_line_buf, m_section_buf);
        platform::write_console(m_stream, line, use_color);
    }
    void flush() override
    {
        std::scoped_lock lock {m_mutex};
        platform::flush_console(m_stream);
    }
    void setTheme(Theme theme) override
    {
        std::scoped_lock lock {m_mutex};
        m_theme = details::PmrTheme::from_theme(theme, *m_resource_p);
    }
    Theme getTheme() const override
    {
        std::scoped_lock lock {m_mutex};
        return m_theme.toTheme();
    }
    void setFormat(FormatOptions format) override
    {
        std::scoped_lock lock {m_mutex};
        m_format = details::PmrFormatOptions::from_options(format, *m_resource_p);
    }
    FormatOptions getFormat() const override
    {
        std::scoped_lock lock {m_mutex};
        return m_format.toFormatOptions();
    }
    void setColorMode(ColorMode mode) override
    {
        std::scoped_lock lock {m_mutex};
        m_color_mode.store(static_cast<std::uint8_t>(mode), std::memory_order_relaxed);
        this->updateColorStateLocked();
    }
    ColorMode getColorMode() const noexcept override
    {
        return static_cast<ColorMode>(m_color_mode.load(std::memory_order_relaxed));
    }
    bool isColorEnabled() const noexcept override
    {
        return m_color_enabled.load(std::memory_order_relaxed);
    }
private:
    void updateColorStateLocked() noexcept
    {
        bool enabled = false;
        switch (this->getColorMode()) {
            case ColorMode::eAlways:
                enabled = true;
                break;
            case ColorMode::eNever:
                enabled = false;
                break;
            case ColorMode::eAuto:
                enabled = platform::probe_console(m_stream).m_supports_truecolor;
                break;
        }
        m_color_enabled.store(enabled, std::memory_order_relaxed);
    }
private:
    mutable std::mutex m_mutex;
    std::pmr::memory_resource * m_resource_p = nullptr;
    platform::ConsoleStream m_stream;
    details::PmrFormatOptions m_format;
    details::PmrTheme m_theme;
    std::pmr::vector<char> m_line_buf;
    std::pmr::vector<char> m_section_buf;
    std::atomic<std::uint8_t> m_color_mode {static_cast<std::uint8_t>(ColorMode::eAuto)};
    std::atomic<bool> m_color_enabled {false};
};

class CallbackSinkImpl final : public Sink
{
public:
    explicit CallbackSinkImpl(std::function<void(const Record &)> callback) :
        m_callback(std::move(callback)) {}
public:
    void write(const Record & record) override
    {
        if (not this->shouldLog(record.m_level) or not m_callback) { return; }
        std::scoped_lock lock {m_mutex};
        m_callback(record);
    }
    void flush() override {}
private:
    std::mutex m_mutex;
    std::function<void(const Record &)> m_callback;
};

} // namespace

namespace details {

StorageRequirements console_sink_storage_requirements(
    const ConsoleSinkOptions & options,
    std::size_t max_message_bytes,
    std::size_t max_line_bytes) noexcept
{
    StorageRequirements req {};
    req += storage_for_shared<ConsoleSinkImpl>();
    req += PmrFormatOptions::storage_requirements(options.getFormat());
    req += PmrTheme::storage_requirements(options.getTheme());
    req += storage_for_vector<char>(std::max<std::size_t>(32, max_line_bytes));
    req += storage_for_vector<char>(std::max<std::size_t>(64, max_message_bytes) + k_section_extra_bytes);
    return req;
}

std::shared_ptr<ConsoleSink> make_console_sink_pmr(
    ConsoleSinkOptions options,
    std::size_t max_message_bytes,
    std::size_t max_line_bytes,
    std::pmr::memory_resource & resource)
{
    std::pmr::polymorphic_allocator<ConsoleSinkImpl> alloc {&resource};
    return std::allocate_shared<ConsoleSinkImpl>(
        alloc, std::move(options), max_message_bytes, max_line_bytes, resource);
}

} // namespace details

std::shared_ptr<ConsoleSink> make_console_sink(
    ConsoleSinkOptions options,
    std::pmr::memory_resource * resource_p)
{
    auto & resource = resource_p ? *resource_p : *std::pmr::get_default_resource();
    return details::make_console_sink_pmr(
        std::move(options), k_default_sink_message_bytes, k_default_sink_line_bytes, resource);
}

std::shared_ptr<Sink> make_callback_sink(
    std::function<void(const Record &)> callback,
    std::pmr::memory_resource * resource_p)
{
    auto & resource = resource_p ? *resource_p : *std::pmr::get_default_resource();
    std::pmr::polymorphic_allocator<CallbackSinkImpl> alloc {&resource};
    return std::allocate_shared<CallbackSinkImpl>(alloc, std::move(callback));
}

} // namespace lcf::log
