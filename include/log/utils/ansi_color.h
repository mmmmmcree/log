#pragma once

#include <log/config/macros.h>
#include <log/declarations/structs.h>
#include <log/export.h>

#include <span>
#include <string>
#include <string_view>

LCF_LOG_EXPORT
namespace lcf::log {

[[nodiscard]] LCF_LOG_API Rgb sample_palette(std::span<const Rgb> stops, double t, bool wrap = false) noexcept;
[[nodiscard]] LCF_LOG_API std::string apply_gradient_ansi(std::string_view utf8_text, std::span<const Rgb> stops, bool bold = false, double phase_shift = 0.0, bool wrap = false);
[[nodiscard]] LCF_LOG_API std::string apply_color_ansi(std::string_view utf8_text, Rgb color, bool bold = false);

} // namespace lcf::log
