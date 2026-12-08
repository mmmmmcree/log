#include <log/log.h>

#include <algorithm>
#include <atomic>
#include <memory>
#include <mutex>
#include <utility>
#include <vector>

namespace lcf::log {

namespace {

namespace stdr = std::ranges;

constexpr int k_library_version = 1;

[[nodiscard]] std::shared_ptr<Logger> make_default_logger_sp();
void retire_logger(const std::shared_ptr<Logger> & logger_sp) noexcept;

class GlobalRegistry
{
public:
    GlobalRegistry() : m_logger_sp(make_default_logger_sp()) {}
    ~GlobalRegistry() noexcept
    {
        if (m_logger_sp) {
            m_logger_sp->requestStop();
            m_logger_sp->drainQueued();
        }
    }
    GlobalRegistry(const GlobalRegistry &) = delete;
    GlobalRegistry & operator=(const GlobalRegistry &) = delete;
public:
    [[nodiscard]] std::error_code configure(const LogOptions & options) noexcept;
    void shutdown() noexcept;
    [[nodiscard]] bool isConfigured() const noexcept { return m_configured.load(std::memory_order_acquire); }
    [[nodiscard]] Logger & defaultLogger();
    [[nodiscard]] std::shared_ptr<Logger> acquireLogger();
private:
    std::mutex m_mutex {};
    std::shared_ptr<Logger> m_logger_sp {};
    std::vector<std::shared_ptr<Logger>> m_retired {};
    std::atomic<bool> m_configured {false};
};

[[nodiscard]] GlobalRegistry & global_registry();

} // namespace

LogGuard::~LogGuard() noexcept { shutdown(); }

int version() noexcept { return k_library_version; }

std::error_code configure(const LogOptions & options) noexcept { return global_registry().configure(options); }
void shutdown() noexcept { global_registry().shutdown(); }
bool is_configured() noexcept { return global_registry().isConfigured(); }
Logger & default_logger() { return global_registry().defaultLogger(); }
ConsoleSink default_console_sink() { return global_registry().acquireLogger()->getConsoleSink(); }
FileSink default_file_sink(std::size_t index) { return global_registry().acquireLogger()->getFileSink(index); }
void set_level(Level level) noexcept { global_registry().acquireLogger()->setLevel(level); }
void set_flush_level(Level level) noexcept { global_registry().acquireLogger()->setFlushLevel(level); }
void flush() noexcept { global_registry().acquireLogger()->flush(); }
std::size_t dispatch_queued(std::size_t max_count) noexcept { return global_registry().acquireLogger()->dispatchQueued(max_count); }
std::size_t drain_queued() noexcept { return global_registry().acquireLogger()->drainQueued(); }
void request_stop() noexcept { global_registry().acquireLogger()->requestStop(); }
bool is_stop_requested() noexcept { return global_registry().acquireLogger()->isStopRequested(); }
bool is_stopped() noexcept { return global_registry().acquireLogger()->isStopped(); }
bool has_pending() noexcept { return global_registry().acquireLogger()->hasPending(); }
std::size_t get_pending_count() noexcept { return global_registry().acquireLogger()->getPendingCount(); }
std::uint64_t get_dropped_count() noexcept { return global_registry().acquireLogger()->getDroppedCount(); }

namespace {

std::error_code GlobalRegistry::configure(const LogOptions & options) noexcept
{
    try {
        auto created = make_logger(options);
        if (not created) { return created.error(); }
        auto next_sp = std::make_shared<Logger>(std::move(*created));
        std::shared_ptr<Logger> previous_sp {};
        {
            std::scoped_lock lock {m_mutex};
            previous_sp = std::move(m_logger_sp);
            m_logger_sp = std::move(next_sp);
            m_configured.store(true, std::memory_order_release);
            if (previous_sp) { m_retired.push_back(previous_sp); }
        }
        retire_logger(previous_sp);
        return {};
    } catch (const std::bad_alloc &) {
        return make_error_code(errc::out_of_memory);
    } catch (...) {
        return make_error_code(errc::unexpected_exception);
    }
}

void GlobalRegistry::shutdown() noexcept
{
    std::shared_ptr<Logger> current_sp {};
    std::vector<std::shared_ptr<Logger>> retired {};
    {
        std::scoped_lock lock {m_mutex};
        current_sp = m_logger_sp;
        retired.swap(m_retired);
        m_logger_sp = make_default_logger_sp();
        m_configured.store(false, std::memory_order_release);
    }
    retire_logger(current_sp);
    stdr::for_each(retired, retire_logger);
}

Logger & GlobalRegistry::defaultLogger()
{
    std::scoped_lock lock {m_mutex};
    return *m_logger_sp;
}

std::shared_ptr<Logger> GlobalRegistry::acquireLogger()
{
    std::scoped_lock lock {m_mutex};
    return m_logger_sp;
}

std::shared_ptr<Logger> make_default_logger_sp()
{
    auto created = make_logger();
    return created ? std::make_shared<Logger>(std::move(*created)) : std::make_shared<Logger>(config::k_default_logger_name);
}

void retire_logger(const std::shared_ptr<Logger> & logger_sp) noexcept
{
    if (not logger_sp) { return; }
    logger_sp->setWakeTarget(nullptr);
    logger_sp->requestStop();
    logger_sp->drainQueued();
}

GlobalRegistry & global_registry()
{
    static GlobalRegistry s_instance;
    return s_instance;
}

} // namespace

} // namespace lcf::log
