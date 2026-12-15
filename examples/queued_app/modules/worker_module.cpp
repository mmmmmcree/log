#include "worker_module.h"

#include <log/log.h>

#include <algorithm>
#include <array>
#include <ranges>

namespace demo {

namespace llog = lcf::log;
namespace stdr = std::ranges;
namespace stdv = std::views;

namespace {

inline constexpr std::array k_pipeline_custom_stops {
    llog::rgb(0xFF7B86),
    llog::rgb(0xFFD166),
    llog::rgb(0x72E3B2),
    llog::rgb(0x03EDF9),
};

} // namespace

void run_worker_pipeline()
{
    llog::trace<llog::rainbow>("trace<rainbow>: worker pipeline bootstrap (slot={})", 0);
    llog::info<llog::green>("info<green>: predefined solid green output - worker_module.cpp");
    llog::info<0x3eb498>("info<0x3eb498>: compile-time hex solid color output (0x3eb498)");
    llog::info<llog::accent>("info<accent>: Violet-Cyan accent gradient output - worker_module.cpp");
    llog::warn<k_pipeline_custom_stops>("warn<custom_stops>: custom 4-stop gradient warning (queue_depth={})", 92);
    llog::critical("critical: simulated watchdog trip on worker #{}", 4);
}

void emit_worker_burst(int count)
{
    stdr::for_each(stdv::iota(1, count + 1), [count](int job_index) {
        if (job_index == count) {
            llog::info<llog::accent>("worker burst {}/{} drained cleanly (external thread)", job_index, count);
        } else {
            llog::debug("worker job {}/{} processed asset \"mesh_{}.bin\"", job_index, count, job_index);
        }
    });
}

} // namespace demo
