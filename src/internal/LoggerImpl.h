#pragma once

#include <log/Logger.h>
#include <log/AnySink.h>
#include <log/config/defaults.h>
#include <log/declarations/enums.h>
#include <log/declarations/structs.h>
#include <log/options.h>
#include <log/sinks.h>
#include <log/utils/AnyWakeableRef.h>
#include <log/utils/handle.h>
#include <log/utils/storage.h>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory_resource>
#include <mutex>
#include <source_location>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace lcf::log::details {

inline constexpr std::size_t k_stack_format_capacity = 1024u;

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

    struct EnqueueResult
    {
        bool m_sync_fallback = false;
        utils::AnyWakeableRef m_wake_target {};
    };
public:
    static std::expected<utils::SharedHandle<LoggerImpl *>, std::error_code> create(const LogOptions & options) noexcept;
    static StorageRequirements storage_requirements(const LogOptions & options) noexcept;
public:
    LoggerImpl(const LogOptions & options, std::size_t sink_capacity, std::size_t batch_capacity, std::pmr::memory_resource & resource);
    LoggerImpl(const LoggerImpl &) = delete;
    LoggerImpl & operator=(const LoggerImpl &) = delete;
    ~LoggerImpl() noexcept;
public:
    void retain() noexcept { m_ref_count.fetch_add(1u, std::memory_order_relaxed); }
    void release() noexcept;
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
    utils::AnyWakeableRef m_wake_target {};

    std::mutex m_drive_mutex {};
    std::pmr::vector<QueuedSlot> m_batch_slots;
    std::pmr::vector<char> m_batch_storage;

    std::atomic<std::size_t> m_pending_count {0};
    std::atomic<std::uint64_t> m_dropped_count {0};
    std::atomic<bool> m_stop_requested {false};
};

} // namespace lcf::log::details
