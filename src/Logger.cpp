#include <log/Logger.h>
#include <log/utils/storage.h>

#include "internal/BoundedWriter.h"
#include "internal/LoggerImpl.h"

#include <array>
#include <mutex>
#include <span>
#include <utility>

namespace lcf::log::utils {

void shared_handle_traits<log::details::LoggerImpl *>::retain(log::details::LoggerImpl * impl_p) noexcept
{
    if (impl_p) { impl_p->retain(); }
}

void shared_handle_traits<log::details::LoggerImpl *>::release(log::details::LoggerImpl * impl_p) noexcept
{
    if (impl_p) { impl_p->release(); }
}

namespace details {

StorageRequirements logger_storage_requirements(const LogOptions & options) noexcept
{
    return log::details::LoggerImpl::storage_requirements(options);
}

} // namespace details

} // namespace lcf::log::utils

namespace lcf::log {

std::string_view Logger::getName() const noexcept
{
    if (not m_impl_sh) { return {}; }
    return m_impl_sh->m_name;
}
void Logger::setLevel(Level level) noexcept { if (m_impl_sh) { m_impl_sh->m_min_level.store(std::to_underlying(level), std::memory_order_relaxed); } }
Level Logger::getLevel() const noexcept
{
    if (not m_impl_sh) { return Level::eOff; }
    return static_cast<Level>(m_impl_sh->m_min_level.load(std::memory_order_relaxed));
}
Level Logger::getFlushLevel() const noexcept
{
    if (not m_impl_sh) { return Level::eOff; }
    return static_cast<Level>(m_impl_sh->m_flush_level.load(std::memory_order_relaxed));
}
DispatchMode Logger::getDispatchMode() const noexcept
{
    if (not m_impl_sh) { return DispatchMode::eSync; }
    return m_impl_sh->m_dispatch_mode;
}
void Logger::flush() noexcept { if (m_impl_sh) { m_impl_sh->flush(); } }
std::size_t Logger::dispatchQueued(std::size_t max_count) noexcept
{
    if (not m_impl_sh) { return 0u; }
    return m_impl_sh->dispatchQueued(max_count);
}
std::size_t Logger::drainQueued() noexcept
{
    if (not m_impl_sh) { return 0u; }
    return m_impl_sh->drainQueued();
}
bool Logger::isStopRequested() const noexcept { return not m_impl_sh or m_impl_sh->m_stop_requested.load(std::memory_order_acquire); }
bool Logger::hasPending() const noexcept { return m_impl_sh and m_impl_sh->m_pending_count.load(std::memory_order_acquire) > 0u; }
std::size_t Logger::getPendingCount() const noexcept
{
    if (not m_impl_sh) { return 0u; }
    return m_impl_sh->m_pending_count.load(std::memory_order_acquire);
}
std::uint64_t Logger::getDroppedCount() const noexcept
{
    if (not m_impl_sh) { return 0u; }
    return m_impl_sh->m_dropped_count.load(std::memory_order_acquire);
}

void Logger::setFlushLevel(Level level) noexcept
{
    if (not m_impl_sh) { return; }
    m_impl_sh->m_flush_level.store(std::to_underlying(level), std::memory_order_relaxed);
    std::scoped_lock lock {m_impl_sh->m_sinks_mutex};
    for (FileSink & file_sink : m_impl_sh->m_file_sinks) { file_sink.setFlushLevel(level); }
}

bool Logger::shouldLog(Level level) const noexcept
{
    const Level current_level = this->getLevel();
    return level < Level::eOff and level >= current_level and current_level != Level::eOff;
}

ConsoleSink Logger::getConsoleSink() const noexcept
{
    if (not m_impl_sh) { return {}; }
    std::scoped_lock lock {m_impl_sh->m_sinks_mutex};
    return m_impl_sh->m_console_sink;
}

FileSink Logger::getFileSink(std::size_t index) const noexcept
{
    if (not m_impl_sh) { return {}; }
    std::scoped_lock lock {m_impl_sh->m_sinks_mutex};
    if (index < m_impl_sh->m_file_sinks.size()) { return m_impl_sh->m_file_sinks[index]; }
    return {};
}

std::size_t Logger::getFileSinkCount() const noexcept
{
    if (not m_impl_sh) { return 0u; }
    std::scoped_lock lock {m_impl_sh->m_sinks_mutex};
    return m_impl_sh->m_file_sinks.size();
}

void Logger::addSink(AnySink sink)
{
    if (not m_impl_sh or not sink) { return; }
    std::scoped_lock lock {m_impl_sh->m_sinks_mutex};
    m_impl_sh->m_sinks.push_back(std::move(sink));
}

void Logger::clearSinks()
{
    if (not m_impl_sh) { return; }
    std::scoped_lock lock {m_impl_sh->m_sinks_mutex};
    m_impl_sh->m_sinks.clear();
    m_impl_sh->m_console_sink = {};
    m_impl_sh->m_file_sinks.clear();
}

void Logger::setWakeTarget(utils::AnyWakeableRef wake_target) noexcept
{
    if (not m_impl_sh) { return; }
    std::scoped_lock lock {m_impl_sh->m_queue_mutex};
    m_impl_sh->m_wake_target = wake_target;
}

void Logger::requestStop() noexcept
{
    if (not m_impl_sh) { return; }
    utils::AnyWakeableRef wake_target {};
    {
        std::scoped_lock lock {m_impl_sh->m_queue_mutex};
        m_impl_sh->m_stop_requested.store(true, std::memory_order_release);
        wake_target = m_impl_sh->m_wake_target;
    }
    wake_target.wake();
}

bool Logger::isStopped() const noexcept
{
    if (not m_impl_sh) { return true; }
    return m_impl_sh->m_stop_requested.load(std::memory_order_acquire) and m_impl_sh->m_pending_count.load(std::memory_order_acquire) == 0u;
}

void Logger::logVFormat(Level level, std::source_location location, std::string_view format_str, std::format_args args, TextStyle style, std::span<const Rgb> custom_palette)
{
    if (not this->shouldLog(level)) { return; }
    const std::size_t max_bytes = m_impl_sh->m_max_message_bytes;
    const auto emit_into = [&](std::span<char> format_buffer) noexcept {
        details::BoundedWriter writer {format_buffer};
        try { std::vformat_to(details::BoundedWriterIterator {writer}, format_str, args); }
        catch (...) { writer.reset(); writer.append(format_str); }
        writer.trimToUtf8Boundary();
        m_impl_sh->submit(m_impl_sh->makeRecord(level, writer.view(), location, style, custom_palette));
    };
    if (max_bytes <= details::k_stack_format_capacity) {
        std::array<char, details::k_stack_format_capacity> stack_buffer {};
        emit_into(std::span<char> {stack_buffer.data(), max_bytes});
    } else {
        std::scoped_lock lock {m_impl_sh->m_format_mutex};
        emit_into(m_impl_sh->m_format_buffer);
    }
}

void Logger::logRaw(Level level, std::source_location location, std::string_view message, TextStyle style, std::span<const Rgb> custom_palette)
{
    if (not this->shouldLog(level)) { return; }
    m_impl_sh->submit(m_impl_sh->makeRecord(level, message, location, style, custom_palette));
}

std::expected<Logger, std::error_code> make_logger(const LogOptions & options) noexcept
{
    auto expected_impl_sh = details::LoggerImpl::create(options);
    if (not expected_impl_sh) { return std::unexpected(expected_impl_sh.error()); }
    return Logger {std::move(*expected_impl_sh)};
}

} // namespace lcf::log
