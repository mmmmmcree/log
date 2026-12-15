#include <log/Logger.h>
#include <log/error.h>
#include <log/utils/storage.h>

#include "internal/BoundedWriter.h"
#include "internal/runtime_config.h"
#include "platform/platform.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <memory>
#include <memory_resource>
#include <mutex>
#include <new>
#include <optional>
#include <ranges>
#include <utility>

namespace lcf::log {

namespace {

namespace stdr = std::ranges;
namespace stdv = std::views;

constexpr std::size_t k_stack_format_capacity = 1024u;
constexpr std::size_t k_inline_sink_snapshot_capacity = 8u;

ConsoleSinkOptions resolve_console_options(const LogOptions & options);
FileSinkOptions resolve_file_options(const LogOptions & options, const FileSinkOptions & file_options);
std::size_t compute_effective_batch_capacity(const LogOptions & options) noexcept;
std::size_t compute_effective_sink_capacity(const LogOptions & options) noexcept;

} // namespace

namespace details {

struct LoggerImpl
{
    struct QueuedSlot
    {
        Record::clock_t::time_point m_timestamp {};
        Level m_level = config::k_default_level;
        std::size_t m_message_length = 0;
        std::source_location m_location {};
        std::uint64_t m_thread_id = 0;
        TextStyle m_style = TextStyle::eDefault;
        std::span<const Rgb> m_custom_palette {};
    };

    struct Config
    {
        std::string_view m_name {};
        std::size_t m_sink_capacity = 0;
        std::span<const AnySink> m_initial_sinks {};
        ConsoleSink m_console_sink {};
        std::span<const FileSink> m_file_sinks {};
        Level m_level = config::k_default_level;
        Level m_flush_level = Level::eOff;
        DispatchMode m_dispatch_mode = config::k_default_dispatch_mode;
        std::size_t m_queue_capacity = 0;
        std::size_t m_batch_capacity = 0;
        std::size_t m_max_message_bytes = config::k_default_max_message_bytes;
        OverflowPolicy m_overflow_policy = config::k_default_overflow_policy;
        AnyWakeableRef m_wake_target {};
    };

    struct EnqueueResult
    {
        bool m_sync_fallback = false;
        AnyWakeableRef m_wake_target {};
    };
public:
    static std::expected<SharedHandle<LoggerImpl>, std::error_code> create(const LogOptions & options) noexcept;
public:
    LoggerImpl(std::pmr::memory_resource & resource, Config config);
    LoggerImpl(const LoggerImpl &) = delete;
    LoggerImpl & operator=(const LoggerImpl &) = delete;
    ~LoggerImpl() noexcept;
public:
    void addRef() noexcept { m_ref_count.fetch_add(1u, std::memory_order_relaxed); }
    void release() noexcept
    {
        if (m_ref_count.fetch_sub(1u, std::memory_order_acq_rel) == 1u) {
            std::pmr::polymorphic_allocator<LoggerImpl> allocator {std::addressof(m_resource)};
            allocator.delete_object(this);
        }
    }
    Record makeRecord(Level level, std::string_view message, std::source_location location, TextStyle style, std::span<const Rgb> custom_palette) const noexcept;
    void flush() noexcept;
    void submit(const Record & record) noexcept;
    std::size_t dispatchQueued(std::size_t max_count) noexcept;
    std::size_t drainQueued() noexcept;
private:
    template <typename Visitor>
    void forEachSink(Visitor && visitor) noexcept;
    void dispatchToSinks(const Record & record) noexcept;
    void dispatchSlot(const QueuedSlot & slot, const char * message_data_p) noexcept;
    void writeSlotLocked(std::size_t slot_index, const Record & record) noexcept;
    void pushSlotLocked(const Record & record) noexcept;
    void overwriteOldestLocked(const Record & record) noexcept;
    EnqueueResult tryEnqueue(const Record & record) noexcept;
    std::size_t popBatch(std::size_t chunk_limit) noexcept;
public:
    std::atomic<std::uint32_t> m_ref_count {1u};
    std::pmr::memory_resource & m_resource;
    std::pmr::string m_name;
    DispatchMode m_dispatch_mode = config::k_default_dispatch_mode;
    OverflowPolicy m_overflow_policy = config::k_default_overflow_policy;
    std::size_t m_max_message_bytes = config::k_default_max_message_bytes;
    std::size_t m_batch_capacity = 0;
    std::atomic<std::uint8_t> m_min_level {std::to_underlying(config::k_default_level)};
    std::atomic<std::uint8_t> m_flush_level {std::to_underlying(Level::eOff)};

    mutable std::mutex m_sinks_mutex {};
    std::pmr::vector<AnySink> m_sinks;
    ConsoleSink m_console_sink {};
    std::pmr::vector<FileSink> m_file_sinks;

    std::mutex m_format_mutex {};
    std::pmr::vector<char> m_format_buffer;

    mutable std::mutex m_queue_mutex {};
    std::pmr::vector<QueuedSlot> m_ring;
    std::pmr::vector<char> m_ring_storage;
    std::size_t m_head = 0;
    std::size_t m_tail = 0;
    std::size_t m_count = 0;
    AnyWakeableRef m_wake_target {};

    std::mutex m_drive_mutex {};
    std::pmr::vector<QueuedSlot> m_batch_slots;
    std::pmr::vector<char> m_batch_storage;

    std::atomic<std::size_t> m_pending_count {0};
    std::atomic<std::uint64_t> m_dropped_count {0};
    std::atomic<bool> m_stop_requested {false};
};

std::expected<SharedHandle<LoggerImpl>, std::error_code> LoggerImpl::create(const LogOptions & options) noexcept
{
    if (options.getDispatchMode() == DispatchMode::eQueued and options.getQueueCapacity() == 0u) {
        return std::unexpected(make_error_code(errc::invalid_queue_capacity));
    }
    if (options.getMaxMessageBytes() == 0u or options.getMaxLineBytes() < k_min_line_bytes) {
        return std::unexpected(make_error_code(errc::invalid_buffer_size));
    }
    std::pmr::memory_resource & resource = options.getMemoryResource();
    const std::size_t max_message_bytes = options.getMaxMessageBytes();
    const std::size_t max_line_bytes = options.getMaxLineBytes();
    const std::size_t batch_capacity = compute_effective_batch_capacity(options);
    const std::size_t sink_capacity = compute_effective_sink_capacity(options);
    try {
        std::vector<AnySink> sinks;
        sinks.reserve(sink_capacity);
        ConsoleSink console_sink {};
        if (options.hasConsole()) {
            console_sink = SinkAccess::makeConsolePmr(resolve_console_options(options), max_message_bytes, max_line_bytes, resource);
            sinks.emplace_back(console_sink);
        }
        std::vector<FileSink> file_sinks;
        file_sinks.reserve(options.getFileOptions().size());
        for (const FileSinkOptions & file_options : options.getFileOptions()) {
            auto expected_file_sink = SinkAccess::makeFilePmr(resolve_file_options(options, file_options), max_message_bytes, max_line_bytes, resource);
            if (not expected_file_sink) { return std::unexpected(expected_file_sink.error()); }
            sinks.emplace_back(*expected_file_sink);
            file_sinks.push_back(std::move(*expected_file_sink));
        }
        for (const AnySink & extra_sink : options.getExtraSinks()) {
            if (extra_sink) { sinks.push_back(extra_sink); }
        }
        Config config {
            .m_name = options.getLoggerName(),
            .m_sink_capacity = sink_capacity,
            .m_initial_sinks = sinks,
            .m_console_sink = std::move(console_sink),
            .m_file_sinks = file_sinks,
            .m_level = options.getLevel(),
            .m_flush_level = options.getFlushLevel().value_or(Level::eOff),
            .m_dispatch_mode = options.getDispatchMode(),
            .m_queue_capacity = options.getQueueCapacity(),
            .m_batch_capacity = batch_capacity,
            .m_max_message_bytes = max_message_bytes,
            .m_overflow_policy = options.getOverflowPolicy(),
            .m_wake_target = options.getWakeTarget(),
        };
        std::pmr::polymorphic_allocator<LoggerImpl> allocator {std::addressof(resource)};
        return SharedHandle<LoggerImpl>::adopt(allocator.new_object<LoggerImpl>(resource, std::move(config)));
    } catch (const std::bad_alloc &) {
        return std::unexpected(make_error_code(errc::out_of_memory));
    } catch (...) {
        return std::unexpected(make_error_code(errc::unexpected_exception));
    }
}

LoggerImpl::LoggerImpl(std::pmr::memory_resource & resource, Config config) :
    m_resource(resource),
    m_name(config.m_name, std::addressof(resource)),
    m_dispatch_mode(config.m_dispatch_mode),
    m_overflow_policy(config.m_overflow_policy),
    m_max_message_bytes(config.m_max_message_bytes),
    m_batch_capacity(config.m_batch_capacity),
    m_min_level(std::to_underlying(config.m_level)),
    m_flush_level(std::to_underlying(config.m_flush_level)),
    m_sinks(std::addressof(resource)),
    m_console_sink(std::move(config.m_console_sink)),
    m_file_sinks(std::addressof(resource)),
    m_format_buffer(std::addressof(resource)),
    m_ring(std::addressof(resource)),
    m_ring_storage(std::addressof(resource)),
    m_wake_target(config.m_wake_target),
    m_batch_slots(std::addressof(resource)),
    m_batch_storage(std::addressof(resource))
{
    if (config.m_sink_capacity > 0u) {
        m_sinks.reserve(config.m_sink_capacity);
        for (const AnySink & sink : config.m_initial_sinks) {
            if (sink) { m_sinks.push_back(sink); }
        }
    }
    if (not config.m_file_sinks.empty()) {
        m_file_sinks.assign_range(config.m_file_sinks);
    }
    if (m_max_message_bytes > k_stack_format_capacity) { m_format_buffer.assign(m_max_message_bytes, '\0'); }
    if (m_dispatch_mode == DispatchMode::eQueued and config.m_queue_capacity > 0u) {
        m_ring.assign(config.m_queue_capacity, QueuedSlot {});
        m_ring_storage.assign(config.m_queue_capacity * m_max_message_bytes, '\0');
        m_batch_slots.assign(m_batch_capacity, QueuedSlot {});
        m_batch_storage.assign(m_batch_capacity * m_max_message_bytes, '\0');
    }
}

LoggerImpl::~LoggerImpl() noexcept
{
    if (m_dispatch_mode == DispatchMode::eQueued and m_pending_count.load(std::memory_order_acquire) > 0u) { this->drainQueued(); }
    this->flush();
}

template <typename Visitor>
void LoggerImpl::forEachSink(Visitor && visitor) noexcept
{
    std::array<AnySink, k_inline_sink_snapshot_capacity> inline_sinks {};
    std::optional<std::pmr::vector<AnySink>> overflow_sinks;
    std::span<const AnySink> sink_snapshot {};
    {
        std::scoped_lock lock {m_sinks_mutex};
        if (m_sinks.size() <= inline_sinks.size()) {
            stdr::copy(m_sinks, inline_sinks.begin());
            sink_snapshot = {inline_sinks.data(), m_sinks.size()};
        } else {
            overflow_sinks.emplace(std::from_range, m_sinks, std::addressof(m_resource));
            sink_snapshot = *overflow_sinks;
        }
    }
    stdr::for_each(sink_snapshot, [&visitor](const AnySink & sink) noexcept { if (sink) { visitor(sink); } });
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

struct LoggerAccess
{
    static std::expected<Logger, std::error_code> create(const LogOptions & options) noexcept
    {
        auto expected_impl_sh = LoggerImpl::create(options);
        if (not expected_impl_sh) { return std::unexpected(expected_impl_sh.error()); }
        return Logger {std::move(*expected_impl_sh)};
    }
};

} // namespace details

void SharedHandleTraits<details::LoggerImpl>::addRef(details::LoggerImpl * impl_p) noexcept
{
    if (impl_p) { impl_p->addRef(); }
}

void SharedHandleTraits<details::LoggerImpl>::release(details::LoggerImpl * impl_p) noexcept
{
    if (impl_p) { impl_p->release(); }
}

Logger::Logger(std::string_view name, std::vector<AnySink> sinks)
{
    std::pmr::memory_resource & resource = *std::pmr::get_default_resource();
    std::pmr::polymorphic_allocator<details::LoggerImpl> allocator {std::addressof(resource)};
    details::LoggerImpl::Config config {.m_name = name, .m_sink_capacity = sinks.size(), .m_initial_sinks = sinks};
    m_impl_sh = SharedHandle<details::LoggerImpl>::adopt(allocator.new_object<details::LoggerImpl>(resource, std::move(config)));
}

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
    return level >= current_level and current_level != Level::eOff;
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

void Logger::setWakeTarget(AnyWakeableRef wake_target) noexcept
{
    if (not m_impl_sh) { return; }
    std::scoped_lock lock {m_impl_sh->m_queue_mutex};
    m_impl_sh->m_wake_target = wake_target;
}

void Logger::requestStop() noexcept
{
    if (not m_impl_sh) { return; }
    AnyWakeableRef wake_target {};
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
        try { std::vformat_to(details::BoundedWriterIterator {&writer}, format_str, args); }
        catch (...) { writer.reset(); writer.append(format_str); }
        writer.trimToUtf8Boundary();
        m_impl_sh->submit(m_impl_sh->makeRecord(level, writer.view(), location, style, custom_palette));
    };
    if (max_bytes <= k_stack_format_capacity) {
        std::array<char, k_stack_format_capacity> stack_buffer {};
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
    return details::LoggerAccess::create(options);
}

template <>
StorageRequirements storage_requirements_of<Logger>(const LogOptions & options) noexcept
{
    if (options.getDispatchMode() == DispatchMode::eQueued and options.getQueueCapacity() == 0u) { return {}; }
    if (options.getMaxMessageBytes() == 0u or options.getMaxLineBytes() < details::k_min_line_bytes) { return {}; }
    StorageRequirements requirements {};
    const std::size_t max_message_bytes = options.getMaxMessageBytes();
    const std::size_t max_line_bytes = options.getMaxLineBytes();
    if (options.hasConsole()) {
        requirements += details::storage_requirements_of<details::ConsoleSinkImpl>(resolve_console_options(options), max_message_bytes, max_line_bytes);
    }
    for (const FileSinkOptions & file_options : options.getFileOptions()) {
        requirements += details::storage_requirements_of<details::FileSinkImpl>(resolve_file_options(options, file_options), max_message_bytes, max_line_bytes);
    }
    requirements += storage_requirements_of<details::LoggerImpl>()
        + details::container_overhead(1u)
        + details::storage_for_string(options.getLoggerName().size())
        + details::container_overhead(7u)
        + storage_requirements_of<AnySink>(compute_effective_sink_capacity(options))
        + storage_requirements_of<SharedHandle<details::FileSinkImpl>>(options.getFileOptions().size());
    if (max_message_bytes > k_stack_format_capacity) { requirements += storage_requirements_of<char>(max_message_bytes); }
    if (options.getDispatchMode() == DispatchMode::eQueued and options.getQueueCapacity() > 0u) {
        const std::size_t batch_capacity = compute_effective_batch_capacity(options);
        requirements += storage_requirements_of<details::LoggerImpl::QueuedSlot>(options.getQueueCapacity())
            + storage_requirements_of<char>(options.getQueueCapacity() * max_message_bytes)
            + storage_requirements_of<details::LoggerImpl::QueuedSlot>(batch_capacity)
            + storage_requirements_of<char>(batch_capacity * max_message_bytes);
    }
    return requirements;
}

namespace {

ConsoleSinkOptions resolve_console_options(const LogOptions & options)
{
    ConsoleSinkOptions resolved_options = *options.getConsoleOptions();
    if (not resolved_options.hasCustomTheme() and options.hasTheme()) { resolved_options.setTheme(*options.getTheme()); }
    if (not resolved_options.hasCustomFormat() and options.hasFormat()) { resolved_options.setFormat(*options.getFormat()); }
    return resolved_options;
}

FileSinkOptions resolve_file_options(const LogOptions & options, const FileSinkOptions & file_options)
{
    FileSinkOptions resolved_options = file_options;
    if (not resolved_options.hasCustomFormat() and options.hasFormat()) { resolved_options.setFormat(*options.getFormat()); }
    if (not resolved_options.hasCustomFlushLevel() and options.hasFlushLevel()) { resolved_options.setFlushLevel(*options.getFlushLevel()); }
    return resolved_options;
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
    const std::size_t initial_count = static_cast<std::size_t>(options.hasConsole()) + options.getFileOptions().size() + options.getExtraSinks().size();
    return std::max(initial_count, options.getMaxSinkCount());
}

} // namespace

} // namespace lcf::log
