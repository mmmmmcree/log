#pragma once

#include <log/color.h>
#include <log/config/macros.h>
#include <log/presets/palettes.h>

LCF_LOG_EXPORT
namespace lcf::log::presets {

// High-contrast dark terminal theme combining violet-cyan neon accents with prism rainbow stops.
inline Theme make_neon_prism_theme()
{
    Theme theme;
    theme.setMutedColor(rgb(0x6E7685))
        .setTextColor(rgb(0xABB2BF))
        .setUseDefaultTextColor(true)
        .setRainbowQuotedStrings(false)
        .setSectionColor(SectionKind::eTimestamp, rgb(0x54877E))
        .setSectionColor(SectionKind::eThreadId, rgb(0x8E94CC))
        .setSectionColor(SectionKind::eLoggerName, rgb(0x4EC4CF))
        .setSectionColor(SectionKind::eSourceLocation, rgb(0x9A86B8))
        .setSectionColor(SectionKind::eLiteral, rgb(0x5A6270))
        .setLevelPalette(Level::eTrace, k_slate_muted)
        .setLevelPalette(Level::eDebug, k_cyan_azure)
        .setLevelPalette(Level::eInfo, k_violet_cyan)
        .setLevelPalette(Level::eWarn, k_amber_coral)
        .setLevelPalette(Level::eError, k_coral_crimson)
        .setLevelPalette(Level::eCritical, k_magenta_crimson)
        .setRainbowPalette(k_prism_rainbow)
        .setAccentPalette(k_violet_cyan);
    return theme;
}

} // namespace lcf::log::presets
