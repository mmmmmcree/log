#include <log/log.h>

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <utility>
#include <vector>

namespace lcf::log {

namespace details {

struct LogGuardAccess
{
    static LogGuard create(std::uint64_t generation) noexcept { return LogGuard {generation}; }
};

} // namespace details

namespace {

namespace stdr = std::ranges;

constexpr int k_library_version = 1;

std::unique_ptr<Logger> make_default_logger_up();
void retire_logger(Logger & logger) noexcept;

class GlobalRegistry
{
public:
    GlobalRegistry() : m_logger_up(make_default_logger_up()) {}
    ~GlobalRegistry() noexcept
    {
        if (m_logger_up) {
            m_logger_up->requestStop();
            m_logger_up->drainQueued();
        }
    }
    GlobalRegistry(const GlobalRegistry &) = delete;
    GlobalRegistry & operator=(const GlobalRegistry &) = delete;
public:
    std::expected<LogGuard, std::error_code> configure(const LogOptions & options) noexcept;
    void shutdown() noexcept { this->shutdownImpl(std::nullopt); }
    void shutdownIfGeneration(std::uint64_t expected_generation) noexcept;
    bool isConfigured() const noexcept { return m_configured.load(std::memory_order_acquire); }
    Logger & defaultLogger();
    Logger acquireLogger();
private:
    void shutdownImpl(std::optional<std::uint64_t> expected_generation) noexcept;
private:
    std::mutex m_mutex {};
    std::unique_ptr<Logger> m_logger_up {};
    std::vector<std::unique_ptr<Logger>> m_retired {};
    std::atomic<std::uint64_t> m_generation {0u};
    std::atomic<bool> m_configured {false};
};

GlobalRegistry & global_registry();

} // namespace

void LogGuard::reset() noexcept
{
    const std::uint64_t generation = std::exchange(m_generation, 0u);
    if (generation != 0u) { global_registry().shutdownIfGeneration(generation); }
}

int version() noexcept { return k_library_version; }

std::expected<LogGuard, std::error_code> configure(const LogOptions & options) noexcept { return global_registry().configure(options); }
void shutdown() noexcept { global_registry().shutdown(); }
bool is_configured() noexcept { return global_registry().isConfigured(); }
Logger & default_logger() { return global_registry().defaultLogger(); }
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

std::expected<LogGuard, std::error_code> GlobalRegistry::configure(const LogOptions & options) noexcept
{
    try {
        auto created = make_logger(options);
        if (not created) { return std::unexpected(created.error()); }
        auto next_up = std::make_unique<Logger>(std::move(*created));
        Logger previous_handle {};
        std::uint64_t generation = 0u;
        {
            std::scoped_lock lock {m_mutex};
            if (m_logger_up) {
                m_retired.reserve(m_retired.size() + 1u);
                previous_handle = *m_logger_up;
                m_retired.push_back(std::move(m_logger_up));
            }
            m_logger_up = std::move(next_up);
            generation = m_generation.fetch_add(1u, std::memory_order_acq_rel) + 1u;
            m_configured.store(true, std::memory_order_release);
        }
        retire_logger(previous_handle);
        return details::LogGuardAccess::create(generation);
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
    auto replacement_up = make_default_logger_up();
    std::unique_ptr<Logger> current_up {};
    std::vector<std::unique_ptr<Logger>> retired {};
    {
        std::scoped_lock lock {m_mutex};
        if (expected_generation.has_value() and m_generation.load(std::memory_order_relaxed) != *expected_generation) {
            return;
        }
        m_generation.fetch_add(1u, std::memory_order_release);
        current_up = std::move(m_logger_up);
        retired.swap(m_retired);
        m_logger_up = std::move(replacement_up);
        m_configured.store(false, std::memory_order_release);
    }
    if (current_up) { retire_logger(*current_up); }
    stdr::for_each(retired, [](std::unique_ptr<Logger> & retired_up) noexcept {
        if (retired_up) { retire_logger(*retired_up); }
    });
}

Logger & GlobalRegistry::defaultLogger()
{
    std::scoped_lock lock {m_mutex};
    return *m_logger_up;
}

Logger GlobalRegistry::acquireLogger()
{
    std::scoped_lock lock {m_mutex};
    return m_logger_up ? *m_logger_up : Logger {};
}

std::unique_ptr<Logger> make_default_logger_up()
{
    auto created = make_logger();
    return created ? std::make_unique<Logger>(std::move(*created)) : std::make_unique<Logger>(config::k_default_logger_name);
}

void retire_logger(Logger & logger) noexcept
{
    if (not logger) { return; }
    logger.setWakeTarget(nullptr);
    logger.requestStop();
    logger.drainQueued();
}

GlobalRegistry & global_registry()
{
    static GlobalRegistry s_instance;
    return s_instance;
}

} // namespace

} // namespace lcf::log
