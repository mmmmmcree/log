#include <log/log.h>

#include <atomic>
#include <mutex>
#include <utility>
#include <vector>

namespace lcf::log {

namespace {

struct GlobalRegistry;

std::shared_ptr<Logger> make_default_logger_sp();
void retire_logger(const std::shared_ptr<Logger> & logger_sp) noexcept;
GlobalRegistry & global_registry();

class LogErrorCategory final : public std::error_category
{
public:
    ~LogErrorCategory() noexcept override = default;
    LogErrorCategory() noexcept = default;
    LogErrorCategory(const LogErrorCategory &) = delete;
    LogErrorCategory(LogErrorCategory &&) = delete;
    LogErrorCategory & operator=(const LogErrorCategory &) = delete;
    LogErrorCategory & operator=(LogErrorCategory &&) = delete;
public:
    const char * name() const noexcept override { return "lcf.log"; }
    std::string message(int value) const override
    {
        switch (static_cast<errc>(value)) {
            case errc::invalid_queue_capacity: { return "queued dispatch requires non-zero queue capacity"; }
            case errc::invalid_buffer_size:    { return "message/line buffer size is below the minimum requirement"; }
            case errc::empty_file_path:        { return "file sink path must not be empty"; }
            case errc::file_open_failed:       { return "failed to open log file"; }
            case errc::out_of_memory:          { return "out of memory"; }
            case errc::unexpected_exception:   { return "unexpected exception"; }
        }
        return "unknown log error";
    }
};

struct GlobalRegistry
{
    std::mutex m_mutex;
    std::shared_ptr<Logger> m_logger_sp;
    std::vector<std::shared_ptr<Logger>> m_retired;
    std::atomic<bool> m_configured {false};

    GlobalRegistry() : m_logger_sp(make_default_logger_sp()) {}
    ~GlobalRegistry() noexcept
    {
        if (m_logger_sp) {
            m_logger_sp->requestStop();
            (void)m_logger_sp->drainAll();
        }
    }

    std::shared_ptr<Logger> acquireLogger()
    {
        std::scoped_lock lock {m_mutex};
        return m_logger_sp;
    }
};

} // namespace

LogGuard::~LogGuard() noexcept
{
    shutdown();
}

const std::error_category & error_category() noexcept
{
    static const LogErrorCategory s_category;
    return s_category;
}

int version() noexcept
{
    return 1;
}

std::error_code configure(LogOptions options) noexcept
{
    try {
        auto created = Logger::create(std::move(options));
        if (not created) { return created.error(); }
        auto next_sp = std::make_shared<Logger>(std::move(*created));
        std::shared_ptr<Logger> previous_sp;
        {
            auto & reg = global_registry();
            std::scoped_lock lock {reg.m_mutex};
            previous_sp = std::move(reg.m_logger_sp);
            reg.m_logger_sp = std::move(next_sp);
            reg.m_configured.store(true, std::memory_order_release);
            if (previous_sp) { reg.m_retired.push_back(previous_sp); }
        }
        retire_logger(previous_sp);
        return {};
    } catch (const std::bad_alloc &) {
        return make_error_code(errc::out_of_memory);
    } catch (...) {
        return make_error_code(errc::unexpected_exception);
    }
}

void shutdown() noexcept
{
    std::shared_ptr<Logger> current_sp;
    std::vector<std::shared_ptr<Logger>> retired;
    {
        auto & reg = global_registry();
        std::scoped_lock lock {reg.m_mutex};
        current_sp = reg.m_logger_sp;
        retired.swap(reg.m_retired);
        reg.m_logger_sp = make_default_logger_sp();
        reg.m_configured.store(false, std::memory_order_release);
    }
    retire_logger(current_sp);
    for (const auto & old_sp : retired) { retire_logger(old_sp); }
}

bool is_configured() noexcept { return global_registry().m_configured.load(std::memory_order_acquire); }

Logger & default_logger()
{
    auto & reg = global_registry();
    std::scoped_lock lock {reg.m_mutex};
    return *reg.m_logger_sp;
}

ConsoleSink default_console_sink() { return global_registry().acquireLogger()->getConsoleSink(); }
FileSink default_file_sink(std::size_t index) { return global_registry().acquireLogger()->getFileSink(index); }
void set_level(Level level) noexcept { global_registry().acquireLogger()->setLevel(level); }
void flush() noexcept { global_registry().acquireLogger()->flush(); }
StepReport drive_one() noexcept { return global_registry().acquireLogger()->driveOne(); }
StepReport drive_batch(std::size_t max_count) noexcept { return global_registry().acquireLogger()->driveBatch(max_count); }
StepReport drain_all() noexcept { return global_registry().acquireLogger()->drainAll(); }
void request_stop() noexcept { global_registry().acquireLogger()->requestStop(); }
bool is_stop_requested() noexcept { return global_registry().acquireLogger()->isStopRequested(); }
bool is_stopped() noexcept { return global_registry().acquireLogger()->isStopped(); }
bool is_idle() noexcept { return global_registry().acquireLogger()->isIdle(); }
bool has_pending() noexcept { return global_registry().acquireLogger()->hasPending(); }
bool can_wait() noexcept { return global_registry().acquireLogger()->canWait(); }
std::size_t get_pending_count() noexcept { return global_registry().acquireLogger()->getPendingCount(); }
std::uint64_t get_dropped_count() noexcept { return global_registry().acquireLogger()->getDroppedCount(); }

namespace {

std::shared_ptr<Logger> make_default_logger_sp()
{
    auto created = Logger::create(LogOptions {});
    return created ? std::make_shared<Logger>(std::move(*created)) : std::make_shared<Logger>("app");
}

void retire_logger(const std::shared_ptr<Logger> & logger_sp) noexcept
{
    if (not logger_sp) { return; }
    logger_sp->setWakeTarget({});
    logger_sp->requestStop();
    (void)logger_sp->drainAll();
}

GlobalRegistry & global_registry()
{
    static GlobalRegistry s_instance;
    return s_instance;
}

} // namespace

} // namespace lcf::log
