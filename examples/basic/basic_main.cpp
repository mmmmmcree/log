#include <log/log.h>

namespace llog = lcf::log;

int main()
{
    auto theme = llog::presets::make_neon_prism_theme();
    theme.setRainbowQuotedStrings(true);

    llog::LogOptions options;
    options
        .setLoggerName("basic")
        .setLevel(llog::Level::eTrace)
        .setTheme(theme)
        .setConsoleOptions(llog::ConsoleSinkOptions {}
            .setSectionEnabled(llog::SectionKind::eSourceLocation, true));

    auto expected_guard = llog::configure(options);
    if (not expected_guard) {
        llog::error("Failed to configure log: {}", expected_guard.error().message());
        return 1;
    }

    llog::trace("trace message (compiled out in Release by default)");
    llog::debug("debug message: version={}", llog::version());
    llog::info("loaded profile \"{}\" in {}ms", "neon-prism", 12);
    llog::info<llog::green>("named solid green output");
    llog::info<0x3eb498>("compile-time hex color 0x3eb498");
    llog::info<llog::rainbow>("rainbow banner");
    llog::warn<llog::presets::k_rose_ice>("rose-ice gradient warning");
    llog::error("simulated error code={}", 42);
    return 0;
}
