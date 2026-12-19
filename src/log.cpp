#include <log/log.h>

#include <atomic>
#include <cstdint>
#include <mutex>
#include <optional>
#include <utility>

namespace lcf::log {

namespace {

Logger make_default_logger() noexcept;
void retire_logger(Logger & logger) noexcept;

class GlobalRegistry
{
public:
    GlobalRegistry() noexcept : m_logger(make_default_logger()) {}
    ~GlobalRegistry() noexcept { retire_logger(m_logger); }
    GlobalRegistry(const GlobalRegistry &) = delete;
    GlobalRegistry & operator=(const GlobalRegistry &) = delete;
public:
    std::expected<std::uint64_t, std::error_code> configure(const LogOptions & options) noexcept;
    void shutdown() noexcept { this->shutdownImpl(std::nullopt); }
    void shutdownIfGeneration(std::uint64_t expected_generation) noexcept;
    bool isConfigured() const noexcept { return m_configured.load(std::memory_order_acquire); }
    Logger acquireLogger();
private:
    void shutdownImpl(std::optional<std::uint64_t> expected_generation) noexcept;
private:
    std::mutex m_mutex {};
    Logger m_logger {};
    std::atomic<std::uint64_t> m_generation {0u};
    std::atomic<bool> m_configured {false};
};

GlobalRegistry & global_registry() noexcept;

} // namespace

void LogGuard::reset() noexcept
{
    const std::uint64_t generation = std::exchange(m_generation, 0u);
    if (generation != 0u) { global_registry().shutdownIfGeneration(generation); }
}

std::expected<LogGuard, std::error_code> configure(const LogOptions & options) noexcept
{
    auto expected_generation = global_registry().configure(options);
    if (not expected_generation) { return std::unexpected(expected_generation.error()); }
    return LogGuard {*expected_generation};
}
void shutdown() noexcept { global_registry().shutdown(); }
bool is_configured() noexcept { return global_registry().isConfigured(); }
Logger default_logger() { return global_registry().acquireLogger(); }
ConsoleSink default_console_sink() { return global_registry().acquireLogger().getConsoleSink(); }
FileSink default_file_sink(std::size_t index) { return global_registry().acquireLogger().getFileSink(index); }
void set_level(Level level) noexcept { global_registry().acquireLogger().setLevel(level); }
void set_flush_level(Level level) noexcept { global_registry().acquireLogger().setFlushLevel(level); }
void flush() noexcept { global_registry().acquireLogger().flush(); }
std::size_t dispatch_queued(std::size_t max_count) noexcept { return global_registry().acquireLogger().dispatchQueued(max_count); }
std::size_t drain_queued() noexcept { return global_registry().acquireLogger().drainQueued(); }
void request_stop() noexcept { global_registry().acquireLogger().requestStop(); }
bool is_stop_requested() noexcept { return global_registry().acquireLogger().isStopRequested(); }
bool is_stopped() noexcept { return global_registry().acquireLogger().isStopped(); }
bool has_pending() noexcept { return global_registry().acquireLogger().hasPending(); }
std::size_t get_pending_count() noexcept { return global_registry().acquireLogger().getPendingCount(); }
std::uint64_t get_dropped_count() noexcept { return global_registry().acquireLogger().getDroppedCount(); }

namespace {

std::expected<std::uint64_t, std::error_code> GlobalRegistry::configure(const LogOptions & options) noexcept
{
    try {
        auto expected_logger = make_logger(options);
        if (not expected_logger) { return std::unexpected(expected_logger.error()); }
        Logger previous_logger {};
        std::uint64_t generation = 0u;
        {
            std::scoped_lock lock {m_mutex};
            previous_logger = std::exchange(m_logger, std::move(*expected_logger));
            generation = m_generation.fetch_add(1u, std::memory_order_acq_rel) + 1u;
            m_configured.store(true, std::memory_order_release);
        }
        retire_logger(previous_logger);
        return generation;
    } catch (const std::bad_alloc &) {
        return std::unexpected(make_error_code(errc::out_of_memory));
    } catch (...) {
        return std::unexpected(make_error_code(errc::unexpected_exception));
    }
}

void GlobalRegistry::shutdownIfGeneration(std::uint64_t expected_generation) noexcept
{
    if (m_generation.load(std::memory_order_acquire) != expected_generation) { return; }
    this->shutdownImpl(expected_generation);
}

void GlobalRegistry::shutdownImpl(std::optional<std::uint64_t> expected_generation) noexcept
{
    Logger replacement_logger = make_default_logger();
    Logger current_logger {};
    {
        std::scoped_lock lock {m_mutex};
        if (expected_generation.has_value() and m_generation.load(std::memory_order_relaxed) != *expected_generation) {
            return;
        }
        m_generation.fetch_add(1u, std::memory_order_release);
        current_logger = std::exchange(m_logger, std::move(replacement_logger));
        m_configured.store(false, std::memory_order_release);
    }
    retire_logger(current_logger);
}

Logger GlobalRegistry::acquireLogger()
{
    std::scoped_lock lock {m_mutex};
    return m_logger;
}

Logger make_default_logger() noexcept
{
    auto expected_logger = make_logger();
    if (expected_logger) { return std::move(*expected_logger); }
    return {};
}

void retire_logger(Logger & logger) noexcept
{
    if (not logger) { return; }
    logger.setWakeTarget(nullptr);
    logger.requestStop();
    logger.drainQueued();
}

GlobalRegistry & global_registry() noexcept
{
    static GlobalRegistry s_instance;
    return s_instance;
}

} // namespace

} // namespace lcf::log
