#include "library_under_test.h"
#include "network_module.h"
#include "worker_module.h"

#include <atomic>
#include <cstddef>
#include <memory_resource>
#include <optional>
#include <semaphore>
#include <thread>
#include <utility>
#include <vector>

namespace {

// Minimal app-owned wakeup primitive satisfying lcf::log::wakeable_c (mirrors lcf::async wakeable).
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
    namespace llog = lcf::log;

    // Declare fixed PMR backing storage BEFORE LogGuard so guard shuts down and releases
    // all persistent Logger/Sink allocations before the monotonic_buffer_resource is destroyed.
    std::vector<std::byte> fixed_storage;
    std::optional<std::pmr::monotonic_buffer_resource> fixed_pool;

    // Ensure graceful stop & drain on scope exit (analogous to lcf::async::ContextGuard).
    llog::LogGuard guard;

    // -------------------------------------------------------------------------
    // Phase 1: Configure all log options once in main() -> applies app-wide.
    //          Default section order keeps fixed-width fields first and places
    //          variable-length (file:line) at the end with its own section color.
    // -------------------------------------------------------------------------
    auto theme = llog::presets::make_neon_prism_theme();
    theme.setRainbowQuotedStrings(true); // Automatically rainbow-color "quoted strings"

    llog::LogOptions sync_options;
    sync_options
        .setLoggerName("demo_app")
        .setLevel(llog::Level::eTrace)
        .setDispatchMode(llog::DispatchMode::eSync)
        .setTheme(theme)
        .setConsole(llog::ConsoleSinkOptions {}
            .setTarget(llog::ConsoleTarget::eStdout)
            .setColorMode(llog::ColorMode::eAuto)
            .setShowSourceLocation(true));

    if (const auto ec = llog::configure(std::move(sync_options))) {
        llog::error("Failed to configure sync log: {}", ec.message());
        return 1;
    }

    llog::info<llog::rainbow>("=== Phase 1: Sync Mode (configured in main(), app-wide; trailing source_location) ===");
    llog::info("color_enabled={}, configured={}, compiled_min_level={}",
        llog::default_console_sink()->isColorEnabled(),
        llog::is_configured(),
        llog::level_name(llog::k_compiled_min_level));

    // Call subsystems in separate .cpp files; neither touches LogOptions.
    demo::start_network_service();
    demo::run_worker_pipeline();

    // -------------------------------------------------------------------------
    // Phase 2: Queued Mode + custom section order/format/colors + fixed PMR
    //          memory resource (zero implicit heap allocations) driven by an
    //          app-owned thread (lcf::log owns zero threads).
    // -------------------------------------------------------------------------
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
        .setConsole(llog::ConsoleSinkOptions {}
            .setTarget(llog::ConsoleTarget::eStdout)
            .setColorMode(llog::ColorMode::eAuto));

    // Size a fixed PMR buffer directly from LogOptions with null_memory_resource() upstream.
    const llog::StorageRequirements req = queued_options.getStorageRequirements();
    fixed_storage.resize(req.m_size_in_bytes + req.m_alignment);
    fixed_pool.emplace(fixed_storage.data(), fixed_storage.size(), std::pmr::null_memory_resource());
    queued_options.setMemoryResource(*fixed_pool);

    if (const auto ec = llog::configure(std::move(queued_options))) {
        llog::error("Failed to configure queued log: {}", ec.message());
        return 1;
    }

    // App owns its own I/O thread (or in a full app, an lcf::async EventContext/Service drives it).
    std::thread io_thread {[&wake_signal]() noexcept {
        while (not llog::is_stopped()) {
            const llog::StepReport report = llog::drive_batch(16);
            if (report.isStopped()) { break; }
            if (llog::can_wait() and not llog::is_stop_requested()) {
                wake_signal.wait();
            }
        }
        (void)llog::drain_all();
    }};

    llog::info<llog::rainbow>(
        "=== Phase 2: Queued Mode (fixed PMR {} bytes, zero implicit heap allocs, app-owned thread) ===",
        req.m_size_in_bytes);

    {
        std::thread net_producer {[] { demo::emit_network_burst(4); }};
        std::thread worker_producer {[] { demo::emit_worker_burst(4); }};
        net_producer.join();
        worker_producer.join();
    }

    llog::request_stop();
    io_thread.join();

    const bool ok = llog::version() == 1
        and llog::is_idle()
        and llog::is_stopped()
        and llog::get_dropped_count() == 0;
    return ok ? 0 : 1;
}
