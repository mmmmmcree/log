#pragma once

#include <log/config/macros.h>
#include <log/declarations/structs.h>

#include <array>

LCF_LOG_EXPORT
namespace lcf::log::presets {

// Uniform-lightness 9-stop prism rainbow tuned for dark terminals (closed loop).
inline constexpr std::array k_prism_rainbow {
    rgb(0xDF728C),
    rgb(0xD88F5C),
    rgb(0xC9A852),
    rgb(0x7EC065),
    rgb(0x38C2A6),
    rgb(0x50B1E2),
    rgb(0x8C8BE6),
    rgb(0xC47AD4),
    rgb(0xDF728C),
};

// Violet -> azure -> neon cyan gradient.
inline constexpr std::array k_violet_cyan {
    rgb(0x9566FF),
    rgb(0x478FFF),
    rgb(0x03EDF9),
};

// Rose -> pink -> orchid -> violet -> ice blue gradient.
inline constexpr std::array k_rose_ice {
    rgb(0xFF68BA),
    rgb(0xFF68D4),
    rgb(0xFF68ED),
    rgb(0xE668FF),
    rgb(0xD768FF),
    rgb(0xA368FF),
    rgb(0x68E2FF),
};

// Semantic level gradient stops.
inline constexpr std::array k_slate_muted {rgb(0x7F848E)};
inline constexpr std::array k_cyan_azure {rgb(0x56B6C2), rgb(0x61AFEF)};
inline constexpr std::array k_amber_coral {rgb(0xFFD166), rgb(0xFF7B86)};
inline constexpr std::array k_coral_crimson {rgb(0xE06C75), rgb(0xD93548)};
inline constexpr std::array k_magenta_crimson {rgb(0xFF68D4), rgb(0xFF3B5C)};

// Warm-to-cool 4-stop accent gradient (coral -> amber -> mint -> cyan).
inline constexpr std::array k_coral_mint_cyan {
    rgb(0xFF7B86),
    rgb(0xFFD166),
    rgb(0x72E3B2),
    rgb(0x03EDF9),
};

} // namespace lcf::log::presets
