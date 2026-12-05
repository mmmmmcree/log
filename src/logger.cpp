#include <log/core/error.h>
#include <log/logger.h>

#include "internal/bounded_writer.h"
#include "internal/runtime_config.h"
#include "platform/platform.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstring>
#include <memory>
#include <memory_resource>
#include <mutex>
#include <new>
#include <utility>

namespace lcf::log {

namespace {

constexpr std::size_t k_stack_format_cap = 1024;
constexpr std::size_t k_inline_sink_snapshot_cap = 8;
constexpr std::size_t k_min_line_bytes = 32;

struct QueuedSlot
{
    Record::clock_t::time_point m_timestamp {};
    Level m_level = Level::eInfo;
    std::size_t m_message_len = 0;
    std::source_location m_location {};
    std::uint64_t m_thread_id = 0;
    TextStyle m_style = TextStyle::eDefault;
    std::span<const Rgb> m_custom_palette {};
};

std::size_t compute_effective_batch_capacity(const LogOptions & options) noexcept
{
    if (options.getDispatchMode() != DispatchMode::eQueued) { return 0; }
    const std::size_t queue_cap = std::max<std::size_t>(1, options.getQueueCapacity());
    const std::size_t requested = options.getBatchCapacity() == 0
        ? LogOptions::k_default_batch_capacity
        : options.getBatchCapacity();
    return std::min(requested, queue_cap);
}

std::size_t compute_effective_sink_capacity(const LogOptions & options) noexcept
{
    const std::size_t initial_count = (options.hasConsole() ? 1u : 0u)
        + options.getFileOptions().size()
        + options.getExtraSinks().size();
    return std::max(initial_count, options.getMaxSinkCount());
}

} // namespace

struct Logger::Impl
{
    std::pmr::memory_resource * m_resource_p = nullptr;
    std::pmr::string m_name;
    DispatchMode m_dispatch_mode = DispatchMode::eSync;
    OverflowPolicy m_overflow_policy = OverflowPolicy::eDropOldest;
    std::size_t m_max_message_bytes = LogOptions::k_default_max_message_bytes;
    std::size_t m_batch_capacity = 0;
    std::atomic<std::uint8_t> m_min_level {static_cast<std::uint8_t>(Level::eInfo)};

    mutable std::mutex m_sinks_mutex;
    std::pmr::vector<std::shared_ptr<Sink>> m_sinks;
    std::shared_ptr<ConsoleSink> m_console_sink_sp;

    std::mutex m_format_mutex;
    std::pmr::vector<char> m_format_buf;

    mutable std::mutex m_queue_mutex;
    std::pmr::vector<QueuedSlot> m_ring;
    std::pmr::vector<char> m_ring_storage;
    std::size_t m_head = 0;
    std::size_t m_tail = 0;
    std::size_t m_count = 0;
    AnyWakeableRef m_wake_target {};

    std::mutex m_drive_mutex;
    std::pmr::vector<QueuedSlot> m_batch_slots;
    std::pmr::vector<char> m_batch_storage;

    std::atomic<std::size_t> m_pending_count {0};
    std::atomic<std::uint64_t> m_dropped_count {0};
    std::atomic<bool> m_stop_requested {false};
    std::atomic<bool> m_stopped {false};

    Impl(std::pmr::memory_resource & resource,
         std::string_view name,
         std::size_t sink_capacity,
         std::span<const std::shared_ptr<Sink>> initial_sinks,
         std::shared_ptr<ConsoleSink> console_sink_sp,
         Level level,
         DispatchMode dispatch_mode,
         std::size_t queue_capacity,
         std::size_t batch_capacity,
         std::size_t max_message_bytes,
         OverflowPolicy overflow_policy,
         AnyWakeableRef wake_target) :
        m_resource_p(&resource),
        m_name(name.data(), name.size(), &resource),
        m_dispatch_mode(dispatch_mode),
        m_overflow_policy(overflow_policy),
        m_max_message_bytes(max_message_bytes),
        m_batch_capacity(batch_capacity),
        m_min_level(static_cast<std::uint8_t>(level)),
        m_sinks(&resource),
        m_console_sink_sp(std::move(console_sink_sp)),
        m_format_buf(&resource),
        m_ring(&resource),
        m_ring_storage(&resource),
        m_wake_target(wake_target),
        m_batch_slots(&resource),
        m_batch_storage(&resource)
    {
        if (sink_capacity > 0) {
            m_sinks.reserve(sink_capacity);
            for (const auto & sink_sp : initial_sinks) {
                if (sink_sp) { m_sinks.push_back(sink_sp); }
            }
        }
        if (m_max_message_bytes > k_stack_format_cap) {
            m_format_buf.assign(m_max_message_bytes, '\0');
        }
        if (m_dispatch_mode == DispatchMode::eQueued and queue_capacity > 0) {
            m_ring.assign(queue_capacity, QueuedSlot {});
            m_ring_storage.assign(queue_capacity * m_max_message_bytes, '\0');
            m_batch_slots.assign(m_batch_capacity, QueuedSlot {});
            m_batch_storage.assign(m_batch_capacity * m_max_message_bytes, '\0');
        }
    }

    ~Impl() noexcept
    {
        if (m_dispatch_mode == DispatchMode::eQueued and m_pending_count.load(std::memory_order_acquire) > 0) {
            (void)this->drainAll();
        }
        this->flush();
    }

    template <typename Fn>
    void forEachSink(Fn && fn) noexcept
    {
        std::array<std::shared_ptr<Sink>, k_inline_sink_snapshot_cap> inline_sinks {};
        std::size_t inline_count = 0;
        std::pmr::vector<std::shared_ptr<Sink>> overflow_sinks {m_resource_p};
        bool used_overflow = false;

        {
            std::scoped_lock lock {m_sinks_mutex};
            if (m_sinks.size() <= inline_sinks.size()) {
                for (const auto & sink_sp : m_sinks) {
                    inline_sinks[inline_count++] = sink_sp;
                }
            } else {
                used_overflow = true;
                overflow_sinks.assign(m_sinks.begin(), m_sinks.end());
            }
        }

        if (not used_overflow) {
            for (std::size_t i = 0; i < inline_count; ++i) {
                if (inline_sinks[i]) { fn(*inline_sinks[i]); }
            }
        } else {
            for (const auto & sink_sp : overflow_sinks) {
                if (sink_sp) { fn(*sink_sp); }
            }
        }
    }

    void dispatchToSinks(const Record & record) noexcept
    {
        this->forEachSink([&record](Sink & sink) noexcept {
            if (sink.shouldLog(record.m_level)) {
                try { sink.write(record); }
                catch (...) {}
            }
        });
    }

    void dispatchSlot(const QueuedSlot & slot, const char * msg_data_p) noexcept
    {
        const Record record {
            .m_timestamp = slot.m_timestamp,
            .m_level = slot.m_level,
            .m_logger_name = std::string_view {m_name.data(), m_name.size()},
            .m_message = std::string_view {msg_data_p, slot.m_message_len},
            .m_location = slot.m_location,
            .m_thread_id = slot.m_thread_id,
            .m_style = slot.m_style,
            .m_custom_palette = slot.m_custom_palette,
        };
        this->dispatchToSinks(record);
    }

    void flush() noexcept
    {
        this->forEachSink([](Sink & sink) noexcept {
            try { sink.flush(); }
            catch (...) {}
        });
    }

    void writeSlotLocked(
        std::size_t slot_index,
        Record::clock_t::time_point timestamp,
        Level level,
        std::string_view message,
        std::source_location location,
        std::uint64_t thread_id,
        TextStyle style,
        std::span<const Rgb> custom_palette) noexcept
    {
        char * dst_p = m_ring_storage.data() + slot_index * m_max_message_bytes;
        details::BoundedWriter writer {dst_p, m_max_message_bytes};
        writer.append(message);
        writer.trimToUtf8Boundary();

        m_ring[slot_index] = QueuedSlot {
            .m_timestamp = timestamp,
            .m_level = level,
            .m_message_len = writer.size(),
            .m_location = location,
            .m_thread_id = thread_id,
            .m_style = style,
            .m_custom_palette = custom_palette,
        };
    }

    void submit(
        Record::clock_t::time_point timestamp,
        Level level,
        std::string_view message,
        std::source_location location,
        std::uint64_t thread_id,
        TextStyle style,
        std::span<const Rgb> custom_palette) noexcept
    {
        if (m_dispatch_mode == DispatchMode::eSync) {
            const Record record {
                .m_timestamp = timestamp,
                .m_level = level,
                .m_logger_name = std::string_view {m_name.data(), m_name.size()},
                .m_message = message,
                .m_location = location,
                .m_thread_id = thread_id,
                .m_style = style,
                .m_custom_palette = custom_palette,
            };
            this->dispatchToSinks(record);
            return;
        }

        if (m_stop_requested.load(std::memory_order_acquire)) {
            m_dropped_count.fetch_add(1, std::memory_order_relaxed);
            return;
        }

        AnyWakeableRef wake_target {};
        bool sync_fallback = false;
        {
            std::scoped_lock lock {m_queue_mutex};
            if (m_ring.empty()) {
                sync_fallback = true;
            } else if (m_count == m_ring.size()) {
                switch (m_overflow_policy) {
                    case OverflowPolicy::eDropNewest:
                        m_dropped_count.fetch_add(1, std::memory_order_relaxed);
                        return;
                    case OverflowPolicy::eDropOldest:
                        this->writeSlotLocked(
                            m_tail, timestamp, level, message, location, thread_id, style, custom_palette);
                        m_tail = (m_tail + 1) % m_ring.size();
                        m_head = m_tail;
                        m_dropped_count.fetch_add(1, std::memory_order_relaxed);
                        wake_target = m_wake_target;
                        break;
                    case OverflowPolicy::eSyncFallback:
                        sync_fallback = true;
                        break;
                }
            } else {
                this->writeSlotLocked(
                    m_tail, timestamp, level, message, location, thread_id, style, custom_palette);
                m_tail = (m_tail + 1) % m_ring.size();
                ++m_count;
                m_pending_count.store(m_count, std::memory_order_release);
                wake_target = m_wake_target;
            }
        }

        if (sync_fallback) {
            const Record record {
                .m_timestamp = timestamp,
                .m_level = level,
                .m_logger_name = std::string_view {m_name.data(), m_name.size()},
                .m_message = message,
                .m_location = location,
                .m_thread_id = thread_id,
                .m_style = style,
                .m_custom_palette = custom_palette,
            };
            this->dispatchToSinks(record);
            return;
        }
        wake_target.wake();
    }

    StepReport driveBatch(std::size_t max_count) noexcept
    {
        if (m_dispatch_mode == DispatchMode::eSync) {
            if (m_stop_requested.load(std::memory_order_acquire)) {
                m_stopped.store(true, std::memory_order_release);
                return StepReport::make_from_stopped();
            }
            return StepReport::make_from_idle();
        }

        if (max_count == 0 or m_batch_capacity == 0) { return StepReport::make_from_idle(); }

        std::scoped_lock drive_lock {m_drive_mutex};
        std::uint64_t total_dispatched = 0;

        while (total_dispatched < max_count) {
            const std::size_t chunk_limit = std::min(
                m_batch_capacity,
                static_cast<std::size_t>(max_count - total_dispatched));
            std::size_t taken = 0;
            bool stopped_now = false;

            {
                std::scoped_lock lock {m_queue_mutex};
                if (m_count == 0) {
                    if (m_stop_requested.load(std::memory_order_acquire)) {
                        m_stopped.store(true, std::memory_order_release);
                        stopped_now = true;
                    }
                } else {
                    taken = std::min(chunk_limit, m_count);
                    for (std::size_t i = 0; i < taken; ++i) {
                        const QueuedSlot & src_slot = m_ring[m_head];
                        m_batch_slots[i] = src_slot;
                        if (src_slot.m_message_len > 0) {
                            const char * src_msg_p = m_ring_storage.data() + m_head * m_max_message_bytes;
                            char * dst_msg_p = m_batch_storage.data() + i * m_max_message_bytes;
                            std::memcpy(dst_msg_p, src_msg_p, src_slot.m_message_len);
                        }
                        m_head = (m_head + 1) % m_ring.size();
                        --m_count;
                    }
                    m_pending_count.store(m_count, std::memory_order_release);
                }
            }

            if (taken == 0) {
                if (stopped_now) { return StepReport::make_from_stopped(total_dispatched); }
                return total_dispatched > 0
                    ? StepReport::make_from_succeeded(total_dispatched)
                    : StepReport::make_from_idle();
            }

            for (std::size_t i = 0; i < taken; ++i) {
                const char * msg_p = m_batch_storage.data() + i * m_max_message_bytes;
                this->dispatchSlot(m_batch_slots[i], msg_p);
            }
            total_dispatched += static_cast<std::uint64_t>(taken);

            if (taken < chunk_limit) { break; }
        }

        return StepReport::make_from_succeeded(total_dispatched);
    }

    StepReport drainAll() noexcept
    {
        std::uint64_t total = 0;
        const std::size_t step_size = m_batch_capacity > 0 ? m_batch_capacity : 64;
        while (true) {
            const StepReport report = this->driveBatch(step_size);
            total += report.getCount();
            if (not report.isSucceeded()) {
                this->flush();
                if (report.isStopped()) { return StepReport::make_from_stopped(total); }
                return total > 0 ? StepReport::make_from_succeeded(total) : StepReport::make_from_idle();
            }
        }
    }
};

StorageRequirements LogOptions::getStorageRequirements() const noexcept
{
    StorageRequirements req {};
    req += details::storage_for_shared<Logger::Impl>();
    req += details::storage_for_string(m_logger_name.size());

    const std::size_t sink_cap = compute_effective_sink_capacity(*this);
    req += details::storage_for_vector<std::shared_ptr<Sink>>(sink_cap);

    const std::size_t max_msg = m_max_message_bytes;
    const std::size_t max_line = m_max_line_bytes;

    if (max_msg > k_stack_format_cap) {
        req += details::storage_for_vector<char>(max_msg);
    }

    if (m_dispatch_mode == DispatchMode::eQueued and m_queue_capacity > 0) {
        const std::size_t batch_cap = compute_effective_batch_capacity(*this);
        req += details::storage_for_vector<QueuedSlot>(m_queue_capacity);
        req += details::storage_for_vector<char>(m_queue_capacity * max_msg);
        req += details::storage_for_vector<QueuedSlot>(batch_cap);
        req += details::storage_for_vector<char>(batch_cap * max_msg);
    }

    if (m_console_options.has_value()) {
        ConsoleSinkOptions resolved = *m_console_options;
        if (not resolved.hasCustomTheme() and m_theme.has_value()) {
            resolved.setTheme(*m_theme);
        }
        if (not resolved.hasCustomFormat() and m_format.has_value()) {
            resolved.setFormat(*m_format);
        }
        req += details::console_sink_storage_requirements(resolved, max_msg, max_line);
    }

    for (const auto & raw_file_opt : m_file_options) {
        FileSinkOptions resolved = raw_file_opt;
        if (not resolved.hasCustomFormat() and m_format.has_value()) {
            resolved.setFormat(*m_format);
        }
        req += details::file_sink_storage_requirements(resolved, max_msg, max_line);
    }

    return req;
}

std::expected<Logger, std::error_code> Logger::create(LogOptions options)
{
    if (options.getDispatchMode() == DispatchMode::eQueued and options.getQueueCapacity() == 0) {
        return std::unexpected(make_error_code(errc::invalid_queue_capacity));
    }
    if (options.getMaxMessageBytes() == 0 or options.getMaxLineBytes() < k_min_line_bytes) {
        return std::unexpected(make_error_code(errc::invalid_buffer_size));
    }

    auto & resource = options.getMemoryResource();
    const std::size_t max_msg = options.getMaxMessageBytes();
    const std::size_t max_line = options.getMaxLineBytes();
    const std::size_t batch_cap = compute_effective_batch_capacity(options);
    const std::size_t sink_cap = compute_effective_sink_capacity(options);

    try {
        std::vector<std::shared_ptr<Sink>> sinks;
        sinks.reserve(sink_cap);
        std::shared_ptr<ConsoleSink> console_sink_sp;

        if (options.hasConsole()) {
            ConsoleSinkOptions console_opt = *options.getConsoleOptions();
            if (not console_opt.hasCustomTheme() and options.hasTheme()) {
                console_opt.setTheme(*options.getTheme());
            }
            if (not console_opt.hasCustomFormat() and options.hasFormat()) {
                console_opt.setFormat(*options.getFormat());
            }
            console_sink_sp = details::make_console_sink_pmr(std::move(console_opt), max_msg, max_line, resource);
            sinks.push_back(console_sink_sp);
        }

        for (const auto & raw_file_opt : options.getFileOptions()) {
            FileSinkOptions file_opt = raw_file_opt;
            if (not file_opt.hasCustomFormat() and options.hasFormat()) {
                file_opt.setFormat(*options.getFormat());
            }
            auto file_sink = details::try_make_file_sink_pmr(std::move(file_opt), max_msg, max_line, resource);
            if (not file_sink) { return std::unexpected(file_sink.error()); }
            sinks.push_back(std::move(*file_sink));
        }

        for (const auto & extra_sp : options.getExtraSinks()) {
            if (extra_sp) { sinks.push_back(extra_sp); }
        }

        std::pmr::polymorphic_allocator<Impl> alloc {&resource};
        auto impl_sp = std::allocate_shared<Impl>(
            alloc,
            resource,
            std::string_view {options.getLoggerName()},
            sink_cap,
            std::span<const std::shared_ptr<Sink>> {sinks},
            std::move(console_sink_sp),
            options.getLevel(),
            options.getDispatchMode(),
            options.getQueueCapacity(),
            batch_cap,
            max_msg,
            options.getOverflowPolicy(),
            options.getWakeTarget());
        return Logger {std::move(impl_sp)};
    } catch (const std::bad_alloc &) {
        return std::unexpected(make_error_code(errc::out_of_memory));
    }
}

Logger::Logger(std::string name, std::vector<std::shared_ptr<Sink>> sinks)
{
    auto & resource = *std::pmr::get_default_resource();
    std::pmr::polymorphic_allocator<Impl> alloc {&resource};
    m_impl_sp = std::allocate_shared<Impl>(
        alloc,
        resource,
        std::string_view {name},
        sinks.size(),
        std::span<const std::shared_ptr<Sink>> {sinks},
        nullptr,
        Level::eInfo,
        DispatchMode::eSync,
        0,
        0,
        LogOptions::k_default_max_message_bytes,
        OverflowPolicy::eDropOldest,
        AnyWakeableRef {});
}

Logger::~Logger() noexcept = default;

std::string_view Logger::getName() const noexcept
{
    return m_impl_sp ? std::string_view {m_impl_sp->m_name.data(), m_impl_sp->m_name.size()} : std::string_view {};
}

void Logger::setLevel(Level level) noexcept
{
    if (not m_impl_sp) { return; }
    m_impl_sp->m_min_level.store(static_cast<std::uint8_t>(level), std::memory_order_relaxed);
}

Level Logger::getLevel() const noexcept
{
    if (not m_impl_sp) { return Level::eOff; }
    return static_cast<Level>(m_impl_sp->m_min_level.load(std::memory_order_relaxed));
}

bool Logger::shouldLog(Level level) const noexcept
{
    const Level current = this->getLevel();
    return level >= current and current != Level::eOff;
}

DispatchMode Logger::getDispatchMode() const noexcept
{
    return m_impl_sp ? m_impl_sp->m_dispatch_mode : DispatchMode::eSync;
}

std::shared_ptr<ConsoleSink> Logger::getConsoleSink() const noexcept
{
    return m_impl_sp ? m_impl_sp->m_console_sink_sp : nullptr;
}

void Logger::addSink(std::shared_ptr<Sink> sink_sp)
{
    if (not m_impl_sp or not sink_sp) { return; }
    std::scoped_lock lock {m_impl_sp->m_sinks_mutex};
    m_impl_sp->m_sinks.push_back(std::move(sink_sp));
}

void Logger::clearSinks()
{
    if (not m_impl_sp) { return; }
    std::scoped_lock lock {m_impl_sp->m_sinks_mutex};
    m_impl_sp->m_sinks.clear();
    m_impl_sp->m_console_sink_sp.reset();
}

void Logger::flush() noexcept
{
    if (m_impl_sp) { m_impl_sp->flush(); }
}

void Logger::setWakeTarget(AnyWakeableRef wake_target) noexcept
{
    if (not m_impl_sp) { return; }
    std::scoped_lock lock {m_impl_sp->m_queue_mutex};
    m_impl_sp->m_wake_target = wake_target;
}

StepReport Logger::driveOne() noexcept
{
    return m_impl_sp ? m_impl_sp->driveBatch(1) : StepReport::make_from_stopped();
}

StepReport Logger::driveBatch(std::size_t max_count) noexcept
{
    return m_impl_sp ? m_impl_sp->driveBatch(max_count) : StepReport::make_from_stopped();
}

StepReport Logger::drainAll() noexcept
{
    return m_impl_sp ? m_impl_sp->drainAll() : StepReport::make_from_stopped();
}

void Logger::requestStop() noexcept
{
    if (not m_impl_sp) { return; }
    m_impl_sp->m_stop_requested.store(true, std::memory_order_release);
    AnyWakeableRef wake_target {};
    {
        std::scoped_lock lock {m_impl_sp->m_queue_mutex};
        wake_target = m_impl_sp->m_wake_target;
    }
    wake_target.wake();
}

bool Logger::isStopRequested() const noexcept
{
    return not m_impl_sp or m_impl_sp->m_stop_requested.load(std::memory_order_acquire);
}

bool Logger::isStopped() const noexcept
{
    if (not m_impl_sp) { return true; }
    if (m_impl_sp->m_stopped.load(std::memory_order_acquire)) { return true; }
    return m_impl_sp->m_stop_requested.load(std::memory_order_acquire) and this->isIdle();
}

bool Logger::isIdle() const noexcept
{
    return not m_impl_sp or m_impl_sp->m_pending_count.load(std::memory_order_acquire) == 0;
}

bool Logger::hasPending() const noexcept
{
    return not this->isIdle();
}

bool Logger::canWait() const noexcept
{
    return this->isIdle();
}

std::size_t Logger::getPendingCount() const noexcept
{
    return m_impl_sp ? m_impl_sp->m_pending_count.load(std::memory_order_acquire) : 0;
}

std::uint64_t Logger::getDroppedCount() const noexcept
{
    return m_impl_sp ? m_impl_sp->m_dropped_count.load(std::memory_order_acquire) : 0;
}

void Logger::logVFormat(
    Level level,
    std::source_location location,
    std::string_view format_str,
    std::format_args args,
    TextStyle style,
    std::span<const Rgb> custom_palette)
{
    if (not this->shouldLog(level)) { return; }

    const std::size_t max_bytes = m_impl_sp->m_max_message_bytes;
    const auto emit_into = [&](std::span<char> buf) noexcept {
        details::BoundedWriter writer {buf};
        try {
            std::vformat_to(details::BoundedWriterIter {&writer}, format_str, args);
        } catch (...) {
            writer.reset();
            writer.append(format_str);
        }
        writer.trimToUtf8Boundary();
        m_impl_sp->submit(
            Record::clock_t::now(),
            level,
            writer.view(),
            location,
            platform::current_thread_id(),
            style,
            custom_palette);
    };

    if (max_bytes <= k_stack_format_cap) {
        std::array<char, k_stack_format_cap> stack_buf;
        emit_into(std::span<char> {stack_buf.data(), max_bytes});
    } else {
        std::scoped_lock lock {m_impl_sp->m_format_mutex};
        emit_into(m_impl_sp->m_format_buf);
    }
}

void Logger::logRaw(
    Level level,
    std::source_location location,
    std::string_view message,
    TextStyle style,
    std::span<const Rgb> custom_palette)
{
    if (not this->shouldLog(level)) { return; }
    m_impl_sp->submit(
        Record::clock_t::now(),
        level,
        message,
        location,
        platform::current_thread_id(),
        style,
        custom_palette);
}

} // namespace lcf::log
