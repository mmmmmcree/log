#include <log/log.h>

namespace llog = lcf::log;

int main()
{
    llog::LogGuard guard;

    llog::LogOptions options;
    options
        .setLoggerName("sandbox")
        .setLevel(llog::Level::eTrace);
    if (const auto ec = llog::configure(options)) {
        llog::error("Failed to configure log: {}", ec.message());
        return 1;
    }

    llog::info<llog::rainbow>("lcf::log sandbox scratchpad (version={})", llog::version());
    llog::debug("ready for quick experiments");
    return 0;
}
