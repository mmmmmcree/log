#include "library_under_test.h"
#include "network_module.h"
#include "worker_module.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <memory_resource>
#include <optional>
#include <semaphore>
#include <thread>
#include <utility>
#include <vector>

namespace {

namespace llog = lcf::log;
namespace stdr = std::ranges;

class AppLogWakeSignal
{
public:
    void wake() noexcept
    {
        if (not m_pending.exchange(true, std::memory_order_acq_rel)) {
            m_semaphore.release();
        }
    }
    void wait() noexcept
    {
        m_semaphore.acquire();
        m_pending.store(false, std::memory_order_release);
    }
private:
    std::atomic<bool> m_pending {false};
    std::binary_semaphore m_semaphore {0};
};

} // namespace

int main()
{
    // Declare fixed PMR backing storage BEFORE LogGuard so shutdown() releases
    // persistent Logger/Sink allocations before monotonic_buffer_resource is destroyed.
    std::vector<std::byte> fixed_storage;
    std::optional<std::pmr::monotonic_buffer_resource> fixed_pool;
    llog::LogGuard guard;

    auto theme = llog::presets::make_neon_prism_theme();
    theme.setRainbowQuotedStrings(true);

    llog::LogOptions sync_options;
    sync_options
        .setLoggerName("demo_app")
        .setLevel(llog::Level::eTrace)
        .setDispatchMode(llog::DispatchMode::eSync)
        .setTheme(theme)
        .setConsoleOptions(llog::ConsoleSinkOptions {}
            .setTarget(llog::ConsoleTarget::eStdout)
            .setColorMode(llog::ColorMode::eAuto)
            .setShowSourceLocation(true));
    if (const auto ec = llog::configure(std::move(sync_options))) {
        llog::error("Failed to configure sync log: {}", ec.message());
        return 1;
    }

    llog::info<llog::rainbow>("=== Phase 1: Sync Mode (configured in main(), app-wide; trailing source_location) ===");
    llog::info("color_enabled={}, configured={}, compiled_min_level={}",
        llog::default_console_sink().isColorEnabled(),
        llog::is_configured(),
        llog::level_name(llog::k_compiled_min_level));
    demo::start_network_service();
    demo::run_worker_pipeline();

    AppLogWakeSignal wake_signal;
    llog::FormatOptions custom_format;
    custom_format
        .setSeparator(" ")
        .setSections({
            llog::SectionOptions::level("[{1}]"),
            llog::SectionOptions::timestamp("{H}:{M}:{S}.{ms}").setColor(llog::rgb(0x54877E)),
            llog::SectionOptions::thread_id("[T{:5}]").setColor(llog::rgb(0x8E94CC)),
            llog::SectionOptions::logger_name("<{}>").setPalette(llog::presets::k_cyan_azure),
            llog::SectionOptions::literal("|").setColor(llog::rgb(0x4B5263)),
            llog::SectionOptions::message(),
            llog::SectionOptions::source_location("@{}:{}").setColor(llog::rgb(0x9A86B8)),
        });

    llog::LogOptions queued_options;
    queued_options
        .setLoggerName("queued_app")
        .setLevel(llog::Level::eDebug)
        .setDispatchMode(llog::DispatchMode::eQueued)
        .setQueueCapacity(128)
        .setBatchCapacity(16)
        .setMaxMessageBytes(256)
        .setMaxLineBytes(2048)
        .setOverflowPolicy(llog::OverflowPolicy::eSyncFallback)
        .setWakeTarget(wake_signal)
        .setTheme(theme)
        .setFormat(std::move(custom_format))
        .setConsoleOptions(llog::ConsoleSinkOptions {}
            .setTarget(llog::ConsoleTarget::eStdout)
            .setColorMode(llog::ColorMode::eAuto));

    const llog::StorageRequirements req = queued_options.getStorageRequirements();
    fixed_storage.resize(req.getSizeInBytes() + req.getAlignment());
    fixed_pool.emplace(fixed_storage.data(), fixed_storage.size(), std::pmr::null_memory_resource());
    queued_options.setMemoryResource(*fixed_pool);
    if (const auto ec = llog::configure(std::move(queued_options))) {
        llog::error("Failed to configure queued log: {}", ec.message());
        return 1;
    }

    std::thread io_thread {[&wake_signal]() noexcept {
        while (not llog::is_stopped()) {
            const llog::StepReport report = llog::drive_batch(16);
            if (report.isStopped()) { break; }
            if (llog::can_wait() and not llog::is_stop_requested()) { wake_signal.wait(); }
        }
        (void)llog::drain_all();
    }};

    llog::info<llog::rainbow>(
        "=== Phase 2: Queued Mode (fixed PMR {} bytes, zero implicit heap allocs, app-owned thread) ===",
        req.getSizeInBytes());
    {
        std::array producers {
            std::thread {[] { demo::emit_network_burst(4); }},
            std::thread {[] { demo::emit_worker_burst(4); }},
        };
        stdr::for_each(producers, &std::thread::join);
    }

    llog::request_stop();
    io_thread.join();

    const bool ok = llog::version() == 1
        and llog::is_idle()
        and llog::is_stopped()
        and llog::get_dropped_count() == 0;
    return ok ? 0 : 1;
}
