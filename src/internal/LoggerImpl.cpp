#include "internal/LoggerImpl.h"

#include <log/error.h>

#include "internal/BoundedWriter.h"
#include "internal/runtime_config.h"
#include "platform/platform.h"

#include <algorithm>
#include <array>
#include <limits>
#include <memory>
#include <new>
#include <optional>
#include <ranges>
#include <utility>

namespace lcf::log::details {

namespace {

namespace stdr = std::ranges;
namespace stdv = std::views;

constexpr std::size_t k_inline_sink_snapshot_capacity = 8u;

template <typename T>
const T * optional_ptr(const std::optional<T> & value) noexcept
{
    if (value.has_value()) { return std::addressof(*value); }
    return nullptr;
}

std::size_t compute_effective_batch_capacity(const LogOptions & options) noexcept
{
    if (options.getDispatchMode() != DispatchMode::eQueued) { return 0u; }
    const std::size_t queue_capacity = std::max<std::size_t>(1u, options.getQueueCapacity());
    std::size_t requested_batch_capacity = options.getBatchCapacity();
    if (requested_batch_capacity == 0u) { requested_batch_capacity = config::k_default_batch_capacity; }
    return std::min(requested_batch_capacity, queue_capacity);
}

std::size_t compute_effective_sink_capacity(const LogOptions & options) noexcept
{
    const std::size_t initial_count =
        static_cast<std::size_t>(options.getConsoleOptions().has_value())
        + options.getFileOptions().size()
        + options.getExtraSinks().size();
    return std::max(initial_count, options.getMaxSinkCount());
}

} // namespace

std::expected<utils::SharedHandle<LoggerImpl *>, std::error_code> LoggerImpl::create(const LogOptions & options) noexcept
{
    if (options.getDispatchMode() == DispatchMode::eQueued and options.getQueueCapacity() == 0u) {
        return std::unexpected(make_error_code(errc::invalid_queue_capacity));
    }
    if (options.getMaxMessageBytes() == 0u or options.getMaxLineBytes() < k_min_line_bytes) {
        return std::unexpected(make_error_code(errc::invalid_buffer_size));
    }
    const std::size_t max_message_bytes = options.getMaxMessageBytes();
    const std::size_t max_line_bytes = options.getMaxLineBytes();
    const std::size_t batch_capacity = compute_effective_batch_capacity(options);
    if (options.getDispatchMode() == DispatchMode::eQueued) {
        constexpr std::size_t k_max_alloc_bytes = static_cast<std::size_t>(std::numeric_limits<std::ptrdiff_t>::max());
        const std::size_t queue_capacity = options.getQueueCapacity();
        if (queue_capacity > k_max_alloc_bytes / max_message_bytes
            or queue_capacity > k_max_alloc_bytes / sizeof(QueuedSlot)
            or batch_capacity > k_max_alloc_bytes / max_message_bytes
            or batch_capacity > k_max_alloc_bytes / sizeof(QueuedSlot)) {
            return std::unexpected(make_error_code(errc::out_of_memory));
        }
    }
    std::pmr::memory_resource & resource = options.getMemoryResource();
    const std::size_t sink_capacity = compute_effective_sink_capacity(options);
    const Theme * fallback_theme_p = optional_ptr(options.getTheme());
    const FormatOptions * fallback_format_p = optional_ptr(options.getFormat());
    try {
        std::pmr::polymorphic_allocator<LoggerImpl> allocator {std::addressof(resource)};
        auto impl_sh = utils::SharedHandle<LoggerImpl *>::adopt(allocator.new_object<LoggerImpl>(options, sink_capacity, batch_capacity, resource));
        if (const auto & console_options = options.getConsoleOptions(); console_options.has_value()) {
            auto expected_console_sh = make_console_sink_impl(*console_options, fallback_theme_p, fallback_format_p, max_message_bytes, max_line_bytes, resource);
            if (not expected_console_sh) { return std::unexpected(expected_console_sh.error()); }
            ConsoleSink console_sink {std::move(*expected_console_sh)};
            impl_sh->m_sinks.emplace_back(console_sink);
            impl_sh->m_console_sink = std::move(console_sink);
        }
        for (const FileSinkOptions & file_options : options.getFileOptions()) {
            auto expected_file_sh = make_file_sink_impl(file_options, fallback_format_p, options.getFlushLevel(), max_message_bytes, max_line_bytes, resource);
            if (not expected_file_sh) { return std::unexpected(expected_file_sh.error()); }
            FileSink file_sink {std::move(*expected_file_sh)};
            impl_sh->m_sinks.emplace_back(file_sink);
            impl_sh->m_file_sinks.push_back(std::move(file_sink));
        }
        for (const AnySink & extra_sink : options.getExtraSinks()) {
            if (extra_sink) { impl_sh->m_sinks.push_back(extra_sink); }
        }
        return impl_sh;
    } catch (const std::bad_alloc &) {
        return std::unexpected(make_error_code(errc::out_of_memory));
    } catch (...) {
        return std::unexpected(make_error_code(errc::unexpected_exception));
    }
}

StorageRequirements LoggerImpl::storage_requirements(const LogOptions & options) noexcept
{
    if (options.getDispatchMode() == DispatchMode::eQueued and options.getQueueCapacity() == 0u) { return {}; }
    if (options.getMaxMessageBytes() == 0u or options.getMaxLineBytes() < k_min_line_bytes) { return {}; }
    const std::size_t max_message_bytes = options.getMaxMessageBytes();
    const std::size_t max_line_bytes = options.getMaxLineBytes();
    const Theme * fallback_theme_p = optional_ptr(options.getTheme());
    const FormatOptions * fallback_format_p = optional_ptr(options.getFormat());
    // Mirror the exact allocation order of LoggerImpl::create() so aligned monotonic buffers need zero slack.
    StorageRequirements requirements = utils::storage_requirements_of<LoggerImpl>()
        + container_overhead(1u)
        + storage_for_string(options.getLoggerName().size())
        + container_overhead(7u)
        + utils::storage_requirements_of<AnySink>(compute_effective_sink_capacity(options))
        + utils::storage_requirements_of<utils::SharedHandle<FileSinkImpl *>>(options.getFileOptions().size());
    if (max_message_bytes > k_stack_format_capacity) { requirements += utils::storage_requirements_of<char>(max_message_bytes); }
    if (options.getDispatchMode() == DispatchMode::eQueued and options.getQueueCapacity() > 0u) {
        const std::size_t batch_capacity = compute_effective_batch_capacity(options);
        requirements += utils::storage_requirements_of<QueuedSlot>(options.getQueueCapacity())
            + utils::storage_requirements_of<char>(saturating_mul(options.getQueueCapacity(), max_message_bytes))
            + utils::storage_requirements_of<QueuedSlot>(batch_capacity)
            + utils::storage_requirements_of<char>(saturating_mul(batch_capacity, max_message_bytes));
    }
    if (const auto & console_options = options.getConsoleOptions(); console_options.has_value()) {
        requirements += console_sink_impl_storage_requirements(*console_options, fallback_theme_p, fallback_format_p, max_message_bytes, max_line_bytes);
    }
    for (const FileSinkOptions & file_options : options.getFileOptions()) {
        requirements += file_sink_impl_storage_requirements(file_options, fallback_format_p, max_message_bytes, max_line_bytes);
    }
    return requirements;
}

LoggerImpl::LoggerImpl(const LogOptions & options, std::size_t sink_capacity, std::size_t batch_capacity, std::pmr::memory_resource & resource) :
    m_resource(resource),
    m_name(options.getLoggerName(), std::addressof(resource)),
    m_dispatch_mode(options.getDispatchMode()),
    m_overflow_policy(options.getOverflowPolicy()),
    m_max_message_bytes(options.getMaxMessageBytes()),
    m_batch_capacity(batch_capacity),
    m_min_level(std::to_underlying(options.getLevel())),
    m_flush_level(std::to_underlying(options.getFlushLevel().value_or(Level::eOff))),
    m_sinks(std::addressof(resource)),
    m_file_sinks(std::addressof(resource)),
    m_format_buffer(std::addressof(resource)),
    m_ring(std::addressof(resource)),
    m_ring_storage(std::addressof(resource)),
    m_wake_target(options.getWakeTarget()),
    m_batch_slots(std::addressof(resource)),
    m_batch_storage(std::addressof(resource))
{
    if (sink_capacity > 0u) { m_sinks.reserve(sink_capacity); }
    if (not options.getFileOptions().empty()) { m_file_sinks.reserve(options.getFileOptions().size()); }
    if (m_max_message_bytes > k_stack_format_capacity) { m_format_buffer.assign(m_max_message_bytes, '\0'); }
    if (m_dispatch_mode == DispatchMode::eQueued and options.getQueueCapacity() > 0u) {
        m_ring.assign(options.getQueueCapacity(), QueuedSlot {});
        m_ring_storage.assign(options.getQueueCapacity() * m_max_message_bytes, '\0');
        m_batch_slots.assign(m_batch_capacity, QueuedSlot {});
        m_batch_storage.assign(m_batch_capacity * m_max_message_bytes, '\0');
    }
}

LoggerImpl::~LoggerImpl() noexcept
{
    if (m_dispatch_mode == DispatchMode::eQueued and m_pending_count.load(std::memory_order_acquire) > 0u) { this->drainQueued(); }
    this->flush();
}

void LoggerImpl::release() noexcept
{
    if (m_ref_count.fetch_sub(1u, std::memory_order_acq_rel) == 1u) {
        std::pmr::polymorphic_allocator<LoggerImpl> allocator {std::addressof(m_resource)};
        allocator.delete_object(this);
    }
}

template <typename Visitor>
void LoggerImpl::forEachSink(Visitor && visitor) noexcept
{
    std::array<AnySink, k_inline_sink_snapshot_capacity> batch {};
    std::size_t offset = 0u;
    while (true) {
        std::size_t batch_count = 0u;
        {
            std::scoped_lock lock {m_sinks_mutex};
            if (offset >= m_sinks.size()) { break; }
            batch_count = std::min(batch.size(), m_sinks.size() - offset);
            stdr::copy_n(m_sinks.data() + offset, batch_count, batch.data());
        }
        for (std::size_t index = 0u; index < batch_count; ++index) {
            if (batch[index]) { visitor(batch[index]); }
            batch[index] = {};
        }
        offset += batch_count;
    }
}

Record LoggerImpl::makeRecord(Level level, std::string_view message, std::source_location location, TextStyle style, std::span<const Rgb> custom_palette) const noexcept
{
    return Record {
        .m_timestamp = Record::clock_t::now(),
        .m_level = level,
        .m_logger_name = m_name,
        .m_message = message,
        .m_location = location,
        .m_thread_id = platform::current_thread_id(),
        .m_style = style,
        .m_custom_palette = custom_palette,
    };
}

void LoggerImpl::dispatchToSinks(const Record & record) noexcept
{
    const Level flush_level = static_cast<Level>(m_flush_level.load(std::memory_order_relaxed));
    const bool auto_flush = (flush_level != Level::eOff and record.m_level >= flush_level);
    this->forEachSink([&record, auto_flush](const AnySink & sink) noexcept {
        if (not sink.shouldLog(record.m_level)) { return; }
        try {
            sink.write(record);
            if (auto_flush) { sink.flush(); }
        } catch (...) {}
    });
}

void LoggerImpl::dispatchSlot(const QueuedSlot & slot, const char * message_data_p) noexcept
{
    const Record record {
        .m_timestamp = slot.m_timestamp,
        .m_level = slot.m_level,
        .m_logger_name = m_name,
        .m_message = {message_data_p, slot.m_message_length},
        .m_location = slot.m_location,
        .m_thread_id = slot.m_thread_id,
        .m_style = slot.m_style,
        .m_custom_palette = slot.m_custom_palette,
    };
    this->dispatchToSinks(record);
}

void LoggerImpl::flush() noexcept
{
    this->forEachSink([](const AnySink & sink) noexcept {
        try { sink.flush(); }
        catch (...) {}
    });
}

void LoggerImpl::writeSlotLocked(std::size_t slot_index, const Record & record) noexcept
{
    BoundedWriter writer {m_ring_storage.data() + slot_index * m_max_message_bytes, m_max_message_bytes};
    writer.append(record.m_message);
    writer.trimToUtf8Boundary();
    m_ring[slot_index] = QueuedSlot {
        .m_timestamp = record.m_timestamp,
        .m_level = record.m_level,
        .m_message_length = writer.size(),
        .m_location = record.m_location,
        .m_thread_id = record.m_thread_id,
        .m_style = record.m_style,
        .m_custom_palette = record.m_custom_palette,
    };
}

void LoggerImpl::pushSlotLocked(const Record & record) noexcept
{
    this->writeSlotLocked(m_tail, record);
    m_tail = (m_tail + 1u) % m_ring.size();
    ++m_count;
    m_pending_count.store(m_count, std::memory_order_release);
}

void LoggerImpl::overwriteOldestLocked(const Record & record) noexcept
{
    this->writeSlotLocked(m_tail, record);
    m_tail = (m_tail + 1u) % m_ring.size();
    m_head = m_tail;
    m_dropped_count.fetch_add(1u, std::memory_order_relaxed);
}

LoggerImpl::EnqueueResult LoggerImpl::tryEnqueue(const Record & record) noexcept
{
    std::scoped_lock lock {m_queue_mutex};
    if (m_stop_requested.load(std::memory_order_acquire)) {
        m_dropped_count.fetch_add(1u, std::memory_order_relaxed);
        return {};
    }
    if (m_ring.empty()) { return {.m_sync_fallback = true}; }
    if (m_count < m_ring.size()) {
        this->pushSlotLocked(record);
        return {.m_wake_target = m_wake_target};
    }
    EnqueueResult enqueue_result {};
    switch (m_overflow_policy) {
        case OverflowPolicy::eDropNewest: { m_dropped_count.fetch_add(1u, std::memory_order_relaxed); } break;
        case OverflowPolicy::eDropOldest: { this->overwriteOldestLocked(record); enqueue_result.m_wake_target = m_wake_target; } break;
        case OverflowPolicy::eSyncFallback: { enqueue_result.m_sync_fallback = true; } break;
    }
    return enqueue_result;
}

void LoggerImpl::submit(const Record & record) noexcept
{
    if (m_dispatch_mode == DispatchMode::eSync) { this->dispatchToSinks(record); return; }
    if (m_stop_requested.load(std::memory_order_acquire)) { m_dropped_count.fetch_add(1u, std::memory_order_relaxed); return; }
    const EnqueueResult enqueue_result = this->tryEnqueue(record);
    if (enqueue_result.m_sync_fallback) { this->dispatchToSinks(record); return; }
    enqueue_result.m_wake_target.wake();
}

std::size_t LoggerImpl::popBatch(std::size_t chunk_limit) noexcept
{
    std::scoped_lock lock {m_queue_mutex};
    if (m_count == 0u) { return 0u; }
    const std::size_t popped_count = std::min(chunk_limit, m_count);
    for (const std::size_t batch_index : stdv::iota(std::size_t {0u}, popped_count)) {
        const QueuedSlot & source_slot = m_ring[m_head];
        m_batch_slots[batch_index] = source_slot;
        if (source_slot.m_message_length > 0u) {
            stdr::copy_n(
                m_ring_storage.data() + m_head * m_max_message_bytes,
                source_slot.m_message_length,
                m_batch_storage.data() + batch_index * m_max_message_bytes);
        }
        m_head = (m_head + 1u) % m_ring.size();
        --m_count;
    }
    m_pending_count.store(m_count, std::memory_order_release);
    return popped_count;
}

std::size_t LoggerImpl::dispatchQueued(std::size_t max_count) noexcept
{
    if (m_dispatch_mode == DispatchMode::eSync or max_count == 0u or m_batch_capacity == 0u) { return 0u; }
    std::scoped_lock drive_lock {m_drive_mutex};
    std::size_t total_dispatched = 0u;
    while (total_dispatched < max_count) {
        const std::size_t chunk_limit = std::min(m_batch_capacity, max_count - total_dispatched);
        const std::size_t popped_count = this->popBatch(chunk_limit);
        if (popped_count == 0u) { break; }
        for (const std::size_t batch_index : stdv::iota(std::size_t {0u}, popped_count)) {
            this->dispatchSlot(m_batch_slots[batch_index], m_batch_storage.data() + batch_index * m_max_message_bytes);
        }
        total_dispatched += popped_count;
        if (popped_count < chunk_limit) { break; }
    }
    return total_dispatched;
}

std::size_t LoggerImpl::drainQueued() noexcept
{
    std::size_t total_dispatched = 0u;
    std::size_t step_size = config::k_default_batch_capacity;
    if (m_batch_capacity > 0u) { step_size = m_batch_capacity; }
    while (true) {
        const std::size_t dispatched = this->dispatchQueued(step_size);
        total_dispatched += dispatched;
        if (dispatched == 0u) {
            this->flush();
            return total_dispatched;
        }
    }
}

} // namespace lcf::log::details
