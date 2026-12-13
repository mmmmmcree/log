#include <log/log.h>

namespace llog = lcf::log;

int main()
{
    llog::LogOptions options;
    options
        .setLoggerName("sandbox")
        .setLevel(llog::Level::eTrace);
    auto log_guard = llog::configure(options);
    if (not log_guard) {
        llog::error("Failed to configure log: {}", log_guard.error().message());
        return 1;
    }

    llog::info<llog::rainbow>("lcf::log sandbox scratchpad (version={})", llog::version());
    llog::debug("ready for quick experiments");
    return 0;
}
