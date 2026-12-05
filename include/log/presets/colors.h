#pragma once

#include <log/config/macros.h>
#include <log/declarations/structs.h>

LCF_LOG_EXPORT
namespace lcf::log {

// Named solid colors tuned for dark terminals.
// Inline namespace allows both lcf::log::green and lcf::log::colors::green.
inline namespace colors {

inline constexpr Rgb red     = rgb(0xE06C75);
inline constexpr Rgb green   = rgb(0x7EC065);
inline constexpr Rgb blue    = rgb(0x61AFEF);
inline constexpr Rgb cyan    = rgb(0x56CFE1);
inline constexpr Rgb yellow  = rgb(0xE5C07B);
inline constexpr Rgb orange  = rgb(0xE8985E);
inline constexpr Rgb magenta = rgb(0xE06CE0);
inline constexpr Rgb purple  = rgb(0xA368FF);
inline constexpr Rgb pink    = rgb(0xFF68BA);
inline constexpr Rgb mint    = rgb(0x3EB498);
inline constexpr Rgb coral   = rgb(0xFF7B86);
inline constexpr Rgb amber   = rgb(0xFFD166);
inline constexpr Rgb violet  = rgb(0x9566FF);
inline constexpr Rgb white   = rgb(0xE6EDF3);
inline constexpr Rgb gray    = rgb(0x80848E);

} // namespace colors

} // namespace lcf::log
