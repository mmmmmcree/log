#include "worker_module.h"

#include <log/log.h>

#include <array>

namespace demo {

namespace {

inline constexpr std::array k_pipeline_custom_stops {
    lcf::log::rgb(0xFF7B86),
    lcf::log::rgb(0xFFD166),
    lcf::log::rgb(0x72E3B2),
    lcf::log::rgb(0x03EDF9),
};

} // namespace

void run_worker_pipeline()
{
    namespace llog = lcf::log;

    // Demonstrates NTTP style tags on standard spdlog-like API (solid colors + gradients).
    llog::trace<llog::rainbow>("trace<rainbow>: worker pipeline bootstrap (slot={})", 0);
    llog::info<llog::green>("info<green>: 预定义单色输出 — worker_module.cpp");
    llog::info<"#3eb498">("info<\"#3eb498\">: 编译期十六进制单色输出 (#3eb498)");
    llog::info<llog::accent>("info<accent>: Violet-Cyan 霓虹强调输出 — worker_module.cpp");
    llog::warn<k_pipeline_custom_stops>("warn<custom_stops>: 自定义 4 色渐变告警 (queue_depth={})", 92);
    llog::critical("critical: simulated watchdog trip on worker #{}", 4);
}

void emit_worker_burst(int count)
{
    namespace llog = lcf::log;

    for (int i = 1; i <= count; ++i) {
        if (i == count) {
            llog::info<llog::accent>("worker burst {}/{} drained cleanly (external thread)", i, count);
        } else {
            llog::debug("worker job {}/{} processed asset \"mesh_{}.bin\"", i, count, i);
        }
    }
}

} // namespace demo
