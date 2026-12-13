#include <log/Logger.h>
#include <log/error.h>

#include "internal/BoundedWriter.h"
#include "internal/runtime_config.h"
#include "platform/platform.h"

#include <algorithm>
#include <array>
#include <atomic>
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

constexpr std::size_t k_stack_format_cap = 1024u;
constexpr std::size_t k_inline_sink_snapshot_cap = 8u;

ConsoleSinkOptions resolve_console_options(const LogOptions & options);
FileSinkOptions resolve_file_options(const LogOptions & options, const FileSinkOptions & raw_options);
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
        std::size_t m_message_len = 0;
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
    static StorageRequirements storage_requirements(const LogOptions & options) noexcept;
    static std::expected<SharedHandle<LoggerImpl>, std::error_code> create(const LogOptions & options) noexcept;
public:
    LoggerImpl(std::pmr::memory_resource & resource, Config cfg);
    LoggerImpl(const LoggerImpl &) = delete;
    LoggerImpl & operator=(const LoggerImpl &) = delete;
    ~LoggerImpl() noexcept;
public:
    void addRef() noexcept { m_ref_count.fetch_add(1u, std::memory_order_relaxed); }
    void release() noexcept
    {
        if (m_ref_count.fetch_sub(1u, std::memory_order_acq_rel) == 1u) {
            std::pmr::polymorphic_allocator<LoggerImpl> alloc {&m_resource};
            alloc.delete_object(this);
        }
    }
    Record makeRecord(Level level, std::string_view message, std::source_location location, TextStyle style, std::span<const Rgb> custom_palette) const noexcept;
    void flush() noexcept;
    void submit(const Record & record) noexcept;
    std::size_t dispatchQueued(std::size_t max_count) noexcept;
    std::size_t drainQueued() noexcept;
private:
    template <typename Fn>
    void forEachSink(Fn && fn) noexcept;
    void dispatchToSinks(const Record & record) noexcept;
    void dispatchSlot(const QueuedSlot & slot, const char * msg_data_p) noexcept;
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
    std::pmr::vector<char> m_format_buf;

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

StorageRequirements LoggerImpl::storage_requirements(const LogOptions & options) noexcept
{
    StorageRequirements req {};
    const std::size_t max_msg = options.getMaxMessageBytes();
    const std::size_t max_line = options.getMaxLineBytes();
    if (options.hasConsole()) {
        req += SinkAccess::console_storage_requirements(resolve_console_options(options), max_msg, max_line);
    }
    for (const auto & raw_file_opt : options.getFileOptions()) {
        req += SinkAccess::file_storage_requirements(resolve_file_options(options, raw_file_opt), max_msg, max_line);
    }
    req += StorageRequirements::for_type<LoggerImpl>();
    req += container_overhead(1u);
    req += storage_for_string(options.getLoggerName().size());
    req += container_overhead(7u);
    req += StorageRequirements::for_type<AnySink>(compute_effective_sink_capacity(options));
    req += StorageRequirements::for_type<FileSink>(options.getFileOptions().size());
    if (max_msg > k_stack_format_cap) { req += StorageRequirements::for_type<char>(max_msg); }
    if (options.getDispatchMode() == DispatchMode::eQueued and options.getQueueCapacity() > 0u) {
        const std::size_t batch_cap = compute_effective_batch_capacity(options);
        req += StorageRequirements::for_type<QueuedSlot>(options.getQueueCapacity());
        req += StorageRequirements::for_type<char>(options.getQueueCapacity() * max_msg);
        req += StorageRequirements::for_type<QueuedSlot>(batch_cap);
        req += StorageRequirements::for_type<char>(batch_cap * max_msg);
    }
    return req;
}

std::expected<SharedHandle<LoggerImpl>, std::error_code> LoggerImpl::create(const LogOptions & options) noexcept
{
    if (options.getDispatchMode() == DispatchMode::eQueued and options.getQueueCapacity() == 0u) {
        return std::unexpected(make_error_code(errc::invalid_queue_capacity));
    }
    if (options.getMaxMessageBytes() == 0u or options.getMaxLineBytes() < k_min_line_bytes) {
        return std::unexpected(make_error_code(errc::invalid_buffer_size));
    }
    auto & resource = options.getMemoryResource();
    const std::size_t max_msg = options.getMaxMessageBytes();
    const std::size_t max_line = options.getMaxLineBytes();
    const std::size_t batch_cap = compute_effective_batch_capacity(options);
    const std::size_t sink_cap = compute_effective_sink_capacity(options);
    try {
        std::vector<AnySink> sinks;
        sinks.reserve(sink_cap);
        ConsoleSink console_sink {};
        if (options.hasConsole()) {
            console_sink = SinkAccess::make_console_pmr(resolve_console_options(options), max_msg, max_line, resource);
            sinks.emplace_back(console_sink);
        }
        std::vector<FileSink> file_sinks;
        file_sinks.reserve(options.getFileOptions().size());
        for (const auto & raw_file_opt : options.getFileOptions()) {
            auto file_sink = SinkAccess::make_file_pmr(resolve_file_options(options, raw_file_opt), max_msg, max_line, resource);
            if (not file_sink) { return std::unexpected(file_sink.error()); }
            sinks.emplace_back(*file_sink);
            file_sinks.push_back(std::move(*file_sink));
        }
        for (const auto & extra : options.getExtraSinks()) {
            if (extra) { sinks.push_back(extra); }
        }
        Config cfg {
            .m_name = options.getLoggerName(),
            .m_sink_capacity = sink_cap,
            .m_initial_sinks = sinks,
            .m_console_sink = std::move(console_sink),
            .m_file_sinks = file_sinks,
            .m_level = options.getLevel(),
            .m_flush_level = options.getFlushLevel().value_or(Level::eOff),
            .m_dispatch_mode = options.getDispatchMode(),
            .m_queue_capacity = options.getQueueCapacity(),
            .m_batch_capacity = batch_cap,
            .m_max_message_bytes = max_msg,
            .m_overflow_policy = options.getOverflowPolicy(),
            .m_wake_target = options.getWakeTarget(),
        };
        std::pmr::polymorphic_allocator<LoggerImpl> alloc {&resource};
        return SharedHandle<LoggerImpl>::adopt(alloc.new_object<LoggerImpl>(resource, std::move(cfg)));
    } catch (const std::bad_alloc &) {
        return std::unexpected(make_error_code(errc::out_of_memory));
    } catch (...) {
        return std::unexpected(make_error_code(errc::unexpected_exception));
    }
}

LoggerImpl::LoggerImpl(std::pmr::memory_resource & resource, Config cfg) :
    m_resource(resource),
    m_name(cfg.m_name.data(), cfg.m_name.size(), &resource),
    m_dispatch_mode(cfg.m_dispatch_mode),
    m_overflow_policy(cfg.m_overflow_policy),
    m_max_message_bytes(cfg.m_max_message_bytes),
    m_batch_capacity(cfg.m_batch_capacity),
    m_min_level(std::to_underlying(cfg.m_level)),
    m_flush_level(std::to_underlying(cfg.m_flush_level)),
    m_sinks(&resource),
    m_console_sink(std::move(cfg.m_console_sink)),
    m_file_sinks(&resource),
    m_format_buf(&resource),
    m_ring(&resource),
    m_ring_storage(&resource),
    m_wake_target(cfg.m_wake_target),
    m_batch_slots(&resource),
    m_batch_storage(&resource)
{
    if (cfg.m_sink_capacity > 0u) {
        m_sinks.reserve(cfg.m_sink_capacity);
        for (const auto & sink : cfg.m_initial_sinks) {
            if (sink) { m_sinks.push_back(sink); }
        }
    }
    if (not cfg.m_file_sinks.empty()) {
        m_file_sinks.assign(cfg.m_file_sinks.begin(), cfg.m_file_sinks.end());
    }
    if (m_max_message_bytes > k_stack_format_cap) { m_format_buf.assign(m_max_message_bytes, '\0'); }
    if (m_dispatch_mode == DispatchMode::eQueued and cfg.m_queue_capacity > 0u) {
        m_ring.assign(cfg.m_queue_capacity, QueuedSlot {});
        m_ring_storage.assign(cfg.m_queue_capacity * m_max_message_bytes, '\0');
        m_batch_slots.assign(m_batch_capacity, QueuedSlot {});
        m_batch_storage.assign(m_batch_capacity * m_max_message_bytes, '\0');
    }
}

LoggerImpl::~LoggerImpl() noexcept
{
    if (m_dispatch_mode == DispatchMode::eQueued and m_pending_count.load(std::memory_order_acquire) > 0u) { this->drainQueued(); }
    this->flush();
}

template <typename Fn>
void LoggerImpl::forEachSink(Fn && fn) noexcept
{
    std::array<AnySink, k_inline_sink_snapshot_cap> inline_sinks {};
    std::optional<std::pmr::vector<AnySink>> overflow_sinks;
    std::span<const AnySink> snapshot {};
    {
        std::scoped_lock lock {m_sinks_mutex};
        if (m_sinks.size() <= inline_sinks.size()) {
            stdr::copy(m_sinks, inline_sinks.begin());
            snapshot = {inline_sinks.data(), m_sinks.size()};
        } else {
            overflow_sinks.emplace(m_sinks.begin(), m_sinks.end(), &m_resource);
            snapshot = *overflow_sinks;
        }
    }
    stdr::for_each(snapshot, [&fn](const AnySink & sink) noexcept { if (sink) { fn(sink); } });
}

Record LoggerImpl::makeRecord(Level level, std::string_view message, std::source_location location, TextStyle style, std::span<const Rgb> custom_palette) const noexcept
{
    return Record {
        .m_timestamp = Record::clock_t::now(),
        .m_level = level,
        .m_logger_name = {m_name.data(), m_name.size()},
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

void LoggerImpl::dispatchSlot(const QueuedSlot & slot, const char * msg_data_p) noexcept
{
    const Record record {
        .m_timestamp = slot.m_timestamp,
        .m_level = slot.m_level,
        .m_logger_name = {m_name.data(), m_name.size()},
        .m_message = {msg_data_p, slot.m_message_len},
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
        .m_message_len = writer.size(),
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
    EnqueueResult result {};
    switch (m_overflow_policy) {
        case OverflowPolicy::eDropNewest: { m_dropped_count.fetch_add(1u, std::memory_order_relaxed); } break;
        case OverflowPolicy::eDropOldest: { this->overwriteOldestLocked(record); result.m_wake_target = m_wake_target; } break;
        case OverflowPolicy::eSyncFallback: { result.m_sync_fallback = true; } break;
    }
    return result;
}

void LoggerImpl::submit(const Record & record) noexcept
{
    if (m_dispatch_mode == DispatchMode::eSync) { this->dispatchToSinks(record); return; }
    if (m_stop_requested.load(std::memory_order_acquire)) { m_dropped_count.fetch_add(1u, std::memory_order_relaxed); return; }
    const EnqueueResult res = this->tryEnqueue(record);
    if (res.m_sync_fallback) { this->dispatchToSinks(record); return; }
    res.m_wake_target.wake();
}

std::size_t LoggerImpl::popBatch(std::size_t chunk_limit) noexcept
{
    std::scoped_lock lock {m_queue_mutex};
    if (m_count == 0u) { return 0u; }
    const std::size_t taken = std::min(chunk_limit, m_count);
    for (const std::size_t i : stdv::iota(std::size_t {0u}, taken)) {
        const QueuedSlot & src_slot = m_ring[m_head];
        m_batch_slots[i] = src_slot;
        if (src_slot.m_message_len > 0u) {
            stdr::copy_n(
                m_ring_storage.data() + m_head * m_max_message_bytes,
                src_slot.m_message_len,
                m_batch_storage.data() + i * m_max_message_bytes);
        }
        m_head = (m_head + 1u) % m_ring.size();
        --m_count;
    }
    m_pending_count.store(m_count, std::memory_order_release);
    return taken;
}

std::size_t LoggerImpl::dispatchQueued(std::size_t max_count) noexcept
{
    if (m_dispatch_mode == DispatchMode::eSync or max_count == 0u or m_batch_capacity == 0u) { return 0u; }
    std::scoped_lock drive_lock {m_drive_mutex};
    std::size_t total_dispatched = 0u;
    while (total_dispatched < max_count) {
        const std::size_t chunk_limit = std::min(m_batch_capacity, max_count - total_dispatched);
        const std::size_t popped = this->popBatch(chunk_limit);
        if (popped == 0u) { break; }
        for (const std::size_t i : stdv::iota(std::size_t {0u}, popped)) {
            this->dispatchSlot(m_batch_slots[i], m_batch_storage.data() + i * m_max_message_bytes);
        }
        total_dispatched += popped;
        if (popped < chunk_limit) { break; }
    }
    return total_dispatched;
}

std::size_t LoggerImpl::drainQueued() noexcept
{
    std::size_t total = 0u;
    const std::size_t step_size = m_batch_capacity > 0u ? m_batch_capacity : config::k_default_batch_capacity;
    while (true) {
        const std::size_t dispatched = this->dispatchQueued(step_size);
        total += dispatched;
        if (dispatched == 0u) {
            this->flush();
            return total;
        }
    }
}

struct LoggerAccess
{
    static std::expected<Logger, std::error_code> create(const LogOptions & options) noexcept
    {
        auto impl_result = LoggerImpl::create(options);
        if (not impl_result) { return std::unexpected(impl_result.error()); }
        return Logger {std::move(*impl_result)};
    }
    static StorageRequirements storage_requirements(const LogOptions & options) noexcept
    {
        return LoggerImpl::storage_requirements(options);
    }
};

} // namespace details

void SharedHandleTraits<details::LoggerImpl>::addRef(details::LoggerImpl * ptr) noexcept
{
    if (ptr) { ptr->addRef(); }
}

void SharedHandleTraits<details::LoggerImpl>::release(details::LoggerImpl * ptr) noexcept
{
    if (ptr) { ptr->release(); }
}

Logger::Logger(std::string_view name, std::vector<AnySink> sinks)
{
    auto & resource = *std::pmr::get_default_resource();
    std::pmr::polymorphic_allocator<details::LoggerImpl> alloc {&resource};
    details::LoggerImpl::Config cfg {.m_name = name, .m_sink_capacity = sinks.size(), .m_initial_sinks = sinks};
    m_impl = SharedHandle<details::LoggerImpl>::adopt(alloc.new_object<details::LoggerImpl>(resource, std::move(cfg)));
}

std::string_view Logger::getName() const noexcept { return m_impl ? std::string_view {m_impl->m_name.data(), m_impl->m_name.size()} : std::string_view {}; }
void Logger::setLevel(Level level) noexcept { if (m_impl) { m_impl->m_min_level.store(std::to_underlying(level), std::memory_order_relaxed); } }
Level Logger::getLevel() const noexcept { return m_impl ? static_cast<Level>(m_impl->m_min_level.load(std::memory_order_relaxed)) : Level::eOff; }
Level Logger::getFlushLevel() const noexcept { return m_impl ? static_cast<Level>(m_impl->m_flush_level.load(std::memory_order_relaxed)) : Level::eOff; }
DispatchMode Logger::getDispatchMode() const noexcept { return m_impl ? m_impl->m_dispatch_mode : DispatchMode::eSync; }
void Logger::flush() noexcept { if (m_impl) { m_impl->flush(); } }
std::size_t Logger::dispatchQueued(std::size_t max_count) noexcept { return m_impl ? m_impl->dispatchQueued(max_count) : 0u; }
std::size_t Logger::drainQueued() noexcept { return m_impl ? m_impl->drainQueued() : 0u; }
bool Logger::isStopRequested() const noexcept { return not m_impl or m_impl->m_stop_requested.load(std::memory_order_acquire); }
bool Logger::hasPending() const noexcept { return m_impl and m_impl->m_pending_count.load(std::memory_order_acquire) > 0u; }
std::size_t Logger::getPendingCount() const noexcept { return m_impl ? m_impl->m_pending_count.load(std::memory_order_acquire) : 0u; }
std::uint64_t Logger::getDroppedCount() const noexcept { return m_impl ? m_impl->m_dropped_count.load(std::memory_order_acquire) : 0u; }

void Logger::setFlushLevel(Level level) noexcept
{
    if (not m_impl) { return; }
    m_impl->m_flush_level.store(std::to_underlying(level), std::memory_order_relaxed);
    std::scoped_lock lock {m_impl->m_sinks_mutex};
    for (auto & file_sink : m_impl->m_file_sinks) { file_sink.setFlushLevel(level); }
}

bool Logger::shouldLog(Level level) const noexcept
{
    const Level current = this->getLevel();
    return level >= current and current != Level::eOff;
}

ConsoleSink Logger::getConsoleSink() const noexcept
{
    if (not m_impl) { return {}; }
    std::scoped_lock lock {m_impl->m_sinks_mutex};
    return m_impl->m_console_sink;
}

FileSink Logger::getFileSink(std::size_t index) const noexcept
{
    if (not m_impl) { return {}; }
    std::scoped_lock lock {m_impl->m_sinks_mutex};
    return index < m_impl->m_file_sinks.size() ? m_impl->m_file_sinks[index] : FileSink {};
}

std::size_t Logger::getFileSinkCount() const noexcept
{
    if (not m_impl) { return 0u; }
    std::scoped_lock lock {m_impl->m_sinks_mutex};
    return m_impl->m_file_sinks.size();
}

void Logger::addSink(AnySink sink)
{
    if (not m_impl or not sink) { return; }
    std::scoped_lock lock {m_impl->m_sinks_mutex};
    m_impl->m_sinks.push_back(std::move(sink));
}

void Logger::clearSinks()
{
    if (not m_impl) { return; }
    std::scoped_lock lock {m_impl->m_sinks_mutex};
    m_impl->m_sinks.clear();
    m_impl->m_console_sink = {};
    m_impl->m_file_sinks.clear();
}

void Logger::setWakeTarget(AnyWakeableRef wake_target) noexcept
{
    if (not m_impl) { return; }
    std::scoped_lock lock {m_impl->m_queue_mutex};
    m_impl->m_wake_target = wake_target;
}

void Logger::requestStop() noexcept
{
    if (not m_impl) { return; }
    AnyWakeableRef wake_target {};
    {
        std::scoped_lock lock {m_impl->m_queue_mutex};
        m_impl->m_stop_requested.store(true, std::memory_order_release);
        wake_target = m_impl->m_wake_target;
    }
    wake_target.wake();
}

bool Logger::isStopped() const noexcept
{
    if (not m_impl) { return true; }
    return m_impl->m_stop_requested.load(std::memory_order_acquire) and m_impl->m_pending_count.load(std::memory_order_acquire) == 0u;
}

void Logger::logVFormat(Level level, std::source_location location, std::string_view format_str, std::format_args args, TextStyle style, std::span<const Rgb> custom_palette)
{
    if (not this->shouldLog(level)) { return; }
    const std::size_t max_bytes = m_impl->m_max_message_bytes;
    const auto emit_into = [&](std::span<char> buf) noexcept {
        details::BoundedWriter writer {buf};
        try { std::vformat_to(details::BoundedWriterIter {&writer}, format_str, args); }
        catch (...) { writer.reset(); writer.append(format_str); }
        writer.trimToUtf8Boundary();
        m_impl->submit(m_impl->makeRecord(level, writer.view(), location, style, custom_palette));
    };
    if (max_bytes <= k_stack_format_cap) {
        std::array<char, k_stack_format_cap> stack_buf {};
        emit_into(std::span<char> {stack_buf.data(), max_bytes});
    } else {
        std::scoped_lock lock {m_impl->m_format_mutex};
        emit_into(m_impl->m_format_buf);
    }
}

void Logger::logRaw(Level level, std::source_location location, std::string_view message, TextStyle style, std::span<const Rgb> custom_palette)
{
    if (not this->shouldLog(level)) { return; }
    m_impl->submit(m_impl->makeRecord(level, message, location, style, custom_palette));
}

std::expected<Logger, std::error_code> make_logger(const LogOptions & options) noexcept
{
    return details::LoggerAccess::create(options);
}

StorageRequirements get_storage_requirements(const LogOptions & options) noexcept
{
    return details::LoggerAccess::storage_requirements(options);
}

namespace {

ConsoleSinkOptions resolve_console_options(const LogOptions & options)
{
    ConsoleSinkOptions resolved = *options.getConsoleOptions();
    if (not resolved.hasCustomTheme() and options.hasTheme()) { resolved.setTheme(*options.getTheme()); }
    if (not resolved.hasCustomFormat() and options.hasFormat()) { resolved.setFormat(*options.getFormat()); }
    return resolved;
}

FileSinkOptions resolve_file_options(const LogOptions & options, const FileSinkOptions & raw_options)
{
    FileSinkOptions resolved = raw_options;
    if (not resolved.hasCustomFormat() and options.hasFormat()) { resolved.setFormat(*options.getFormat()); }
    if (not resolved.hasCustomFlushLevel() and options.hasFlushLevel()) { resolved.setFlushLevel(*options.getFlushLevel()); }
    return resolved;
}

std::size_t compute_effective_batch_capacity(const LogOptions & options) noexcept
{
    if (options.getDispatchMode() != DispatchMode::eQueued) { return 0u; }
    const std::size_t queue_cap = std::max<std::size_t>(1u, options.getQueueCapacity());
    const std::size_t requested = options.getBatchCapacity() == 0u ? config::k_default_batch_capacity : options.getBatchCapacity();
    return std::min(requested, queue_cap);
}

std::size_t compute_effective_sink_capacity(const LogOptions & options) noexcept
{
    const std::size_t initial_count = static_cast<std::size_t>(options.hasConsole()) + options.getFileOptions().size() + options.getExtraSinks().size();
    return std::max(initial_count, options.getMaxSinkCount());
}

} // namespace

} // namespace lcf::log
