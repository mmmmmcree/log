#pragma once

#include <log/color.h>
#include <log/config/macros.h>
#include <log/declarations/concepts.h>
#include <log/declarations/enums.h>
#include <log/declarations/structs.h>
#include <log/export.h>
#include <log/format.h>
#include <log/sink.h>

#include <cstddef>
#include <memory>
#include <memory_resource>
#include <optional>
#include <span>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

LCF_LOG_EXPORT
namespace lcf::log {

class LogOptions
{
public:
    static constexpr std::size_t k_default_queue_capacity = 1024;
    static constexpr std::size_t k_default_batch_capacity = 64;
    static constexpr std::size_t k_default_max_message_bytes = 512;
    static constexpr std::size_t k_default_max_line_bytes = 2048;
public:
    ~LogOptions() noexcept = default;
    LogOptions() = default;
    LogOptions(const LogOptions &) = default;
    LogOptions(LogOptions &&) noexcept = default;
    LogOptions & operator=(const LogOptions &) = default;
    LogOptions & operator=(LogOptions &&) noexcept = default;
public:
    LogOptions & setLoggerName(std::string name) { m_logger_name = std::move(name); return *this; }
    LogOptions & setLevel(Level level) noexcept { m_level = level; return *this; }
    LogOptions & setDispatchMode(DispatchMode mode) noexcept { m_dispatch_mode = mode; return *this; }
    LogOptions & setQueueCapacity(std::size_t capacity) noexcept { m_queue_capacity = capacity; return *this; }
    LogOptions & setBatchCapacity(std::size_t capacity) noexcept { m_batch_capacity = capacity; return *this; }
    LogOptions & setMaxMessageBytes(std::size_t bytes) noexcept { m_max_message_bytes = bytes; return *this; }
    LogOptions & setMaxLineBytes(std::size_t bytes) noexcept { m_max_line_bytes = bytes; return *this; }
    LogOptions & setMaxSinkCount(std::size_t count) noexcept { m_max_sink_count = count; return *this; }
    LogOptions & setOverflowPolicy(OverflowPolicy policy) noexcept { m_overflow_policy = policy; return *this; }
    LogOptions & setWakeTarget(AnyWakeableRef wake_target) noexcept { m_wake_target = wake_target; return *this; }
    template <wakeable_c Target>
    requires (not std::same_as<std::remove_cv_t<Target>, AnyWakeableRef>) and (not std::is_const_v<Target>)
    LogOptions & setWakeTarget(Target & wake_target) noexcept
    { return this->setWakeTarget(AnyWakeableRef {wake_target}); }
    // Borrowed PMR resource used by the persistent Logger and built-in sinks.
    // Must outlive the Logger (or outlive LogGuard / shutdown() for the global logger).
    LogOptions & setMemoryResource(std::pmr::memory_resource & resource) noexcept
    { m_memory_resource_p = std::addressof(resource); return *this; }
    LogOptions & setTheme(Theme theme) { m_theme = std::move(theme); return *this; }
    LogOptions & setFormat(FormatOptions format) { m_format = std::move(format); return *this; }
    FormatOptions & format()
    {
        if (not m_format.has_value()) { m_format = FormatOptions::make_default(); }
        return *m_format;
    }
    LogOptions & setConsole(ConsoleSinkOptions options) { m_console_options = std::move(options); return *this; }
    LogOptions & disableConsole() noexcept { m_console_options.reset(); return *this; }
    LogOptions & addFile(FileSinkOptions options) { m_file_options.push_back(std::move(options)); return *this; }
    LogOptions & addSink(std::shared_ptr<Sink> sink_sp)
    {
        if (sink_sp) { m_extra_sinks.push_back(std::move(sink_sp)); }
        return *this;
    }
public:
    LCF_LOG_API StorageRequirements getStorageRequirements() const noexcept;
    const std::string & getLoggerName() const noexcept { return m_logger_name; }
    Level getLevel() const noexcept { return m_level; }
    DispatchMode getDispatchMode() const noexcept { return m_dispatch_mode; }
    std::size_t getQueueCapacity() const noexcept { return m_queue_capacity; }
    std::size_t getBatchCapacity() const noexcept { return m_batch_capacity; }
    std::size_t getMaxMessageBytes() const noexcept { return m_max_message_bytes; }
    std::size_t getMaxLineBytes() const noexcept { return m_max_line_bytes; }
    std::size_t getMaxSinkCount() const noexcept { return m_max_sink_count; }
    OverflowPolicy getOverflowPolicy() const noexcept { return m_overflow_policy; }
    AnyWakeableRef getWakeTarget() const noexcept { return m_wake_target; }
    std::pmr::memory_resource & getMemoryResource() const noexcept
    { return m_memory_resource_p ? *m_memory_resource_p : *std::pmr::get_default_resource(); }
    std::pmr::memory_resource * getMemoryResourcePtr() const noexcept { return m_memory_resource_p; }
    bool hasTheme() const noexcept { return m_theme.has_value(); }
    const std::optional<Theme> & getTheme() const noexcept { return m_theme; }
    bool hasFormat() const noexcept { return m_format.has_value(); }
    const std::optional<FormatOptions> & getFormat() const noexcept { return m_format; }
    bool hasConsole() const noexcept { return m_console_options.has_value(); }
    const std::optional<ConsoleSinkOptions> & getConsoleOptions() const noexcept { return m_console_options; }
    std::span<const FileSinkOptions> getFileOptions() const noexcept { return m_file_options; }
    std::span<const std::shared_ptr<Sink>> getExtraSinks() const noexcept { return m_extra_sinks; }
private:
    std::string m_logger_name = "app";
    Level m_level = Level::eInfo;
    DispatchMode m_dispatch_mode = DispatchMode::eSync;
    std::size_t m_queue_capacity = k_default_queue_capacity;
    std::size_t m_batch_capacity = k_default_batch_capacity;
    std::size_t m_max_message_bytes = k_default_max_message_bytes;
    std::size_t m_max_line_bytes = k_default_max_line_bytes;
    std::size_t m_max_sink_count = 0;
    OverflowPolicy m_overflow_policy = OverflowPolicy::eDropOldest;
    AnyWakeableRef m_wake_target {};
    std::pmr::memory_resource * m_memory_resource_p = nullptr;
    std::optional<Theme> m_theme {};
    std::optional<FormatOptions> m_format {};
    std::optional<ConsoleSinkOptions> m_console_options {ConsoleSinkOptions {}};
    std::vector<FileSinkOptions> m_file_options {};
    std::vector<std::shared_ptr<Sink>> m_extra_sinks {};
};

} // namespace lcf::log
