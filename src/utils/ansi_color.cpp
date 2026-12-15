#include <log/utils/ansi_color.h>

#include "internal/BoundedWriter.h"
#include "internal/runtime_config.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <ranges>
#include <string>
#include <utility>

namespace lcf::log {

namespace {

namespace stdr = std::ranges;
namespace stdv = std::views;

struct Utf8Unit
{
    std::string_view m_slice;
    std::uint32_t m_codepoint = 0;
    int m_width = 1;
    std::size_t m_next_pos = 0;
};

constexpr std::size_t k_sgr_buffer_bytes = 32u;
constexpr std::uint32_t k_utf8_payload_mask = 0x3Fu;
constexpr unsigned k_utf8_payload_bits = 6u;

Rgb blend_rgb(Rgb lhs, Rgb rhs, double factor) noexcept;
double wrap_phase_unit(double phase, bool ping_pong) noexcept;
void emit_solid_to_writer(details::BoundedWriter & writer, std::string_view utf8_text, Rgb color, bool bold) noexcept;
void emit_gradient_to_writer(details::BoundedWriter & writer, std::string_view utf8_text, std::span<const Rgb> palette_stops, bool bold, double phase_shift, bool wrap) noexcept;
void emit_solid_to_string(std::string & output_string, std::string_view utf8_text, Rgb color, bool bold);
void emit_gradient_to_string(std::string & output_string, std::string_view utf8_text, std::span<const Rgb> palette_stops, bool bold, double phase_shift, bool wrap);

} // namespace

namespace details {

void append_color_ansi_to(BoundedWriter & writer, std::string_view utf8_text, Rgb color, bool bold) noexcept
{
    emit_solid_to_writer(writer, utf8_text, color, bold);
}

void append_gradient_ansi_to(BoundedWriter & writer, std::string_view utf8_text, std::span<const Rgb> palette_stops, bool bold, double phase_shift, bool wrap) noexcept
{
    emit_gradient_to_writer(writer, utf8_text, palette_stops, bold, phase_shift, wrap);
}

} // namespace details

Rgb sample_palette(std::span<const Rgb> palette_stops, double position, bool wrap) noexcept
{
    if (palette_stops.empty()) { return Rgb {255u, 255u, 255u}; }
    if (palette_stops.size() == 1u) { return palette_stops[0]; }
    if (wrap) { position = wrap_phase_unit(position, palette_stops.front() != palette_stops.back()); }
    else { position = std::clamp(position, 0.0, 1.0); }
    const double scaled_position = position * static_cast<double>(palette_stops.size() - 1u);
    const std::size_t segment_index = std::min(palette_stops.size() - 2u, static_cast<std::size_t>(scaled_position));
    return blend_rgb(palette_stops[segment_index], palette_stops[segment_index + 1u], scaled_position - static_cast<double>(segment_index));
}

std::string apply_color_ansi(std::string_view utf8_text, Rgb color, bool bold)
{
    if (utf8_text.empty()) { return {}; }
    std::string ansi_text;
    ansi_text.reserve(utf8_text.size() + 28u);
    emit_solid_to_string(ansi_text, utf8_text, color, bold);
    return ansi_text;
}

std::string apply_gradient_ansi(std::string_view utf8_text, std::span<const Rgb> palette_stops, bool bold, double phase_shift, bool wrap)
{
    if (utf8_text.empty()) { return {}; }
    std::string ansi_text;
    ansi_text.reserve(utf8_text.size() * 6u + 32u);
    emit_gradient_to_string(ansi_text, utf8_text, palette_stops, bold, phase_shift, wrap);
    return ansi_text;
}

namespace {

// Periodic phase wrap: phase - floor(phase) wraps into [0, 1); 1 - |2 * phase - 1| folds into a triangle wave for open palettes.
double wrap_phase_unit(double phase, bool ping_pong) noexcept
{
    phase -= std::floor(phase);
    if (ping_pong) { return 1.0 - std::abs(2.0 * phase - 1.0); }
    return phase;
}

Rgb blend_rgb(Rgb lhs, Rgb rhs, double factor) noexcept
{
    factor = std::clamp(factor, 0.0, 1.0);
    const auto lerp_channel = [factor](std::uint8_t lhs_channel, std::uint8_t rhs_channel) noexcept -> std::uint8_t {
        const double blended = static_cast<double>(lhs_channel) + (static_cast<double>(rhs_channel) - static_cast<double>(lhs_channel)) * factor;
        return static_cast<std::uint8_t>(std::clamp(std::lround(blended), 0L, 255L));
    };
    return Rgb {lerp_channel(lhs.m_r, rhs.m_r), lerp_channel(lhs.m_g, rhs.m_g), lerp_channel(lhs.m_b, rhs.m_b)};
}

// Unsigned wrap-around range check: tests min_codepoint <= codepoint <= max_codepoint in a single unsigned comparison.
constexpr bool in_codepoint_range(std::uint32_t codepoint, std::uint32_t min_codepoint, std::uint32_t max_codepoint) noexcept
{
    return (codepoint - min_codepoint) <= (max_codepoint - min_codepoint);
}

constexpr bool is_wide_codepoint(std::uint32_t codepoint) noexcept
{
    if (codepoint < 0x1100u) { return false; }
    constexpr std::array<std::pair<std::uint32_t, std::uint32_t>, 9> k_wide_ranges {{
        {0x1100u, 0x115Fu}, {0x2E80u, 0x4DBFu}, {0x4E00u, 0xA4CFu},
        {0xAC00u, 0xD7AFu}, {0xF900u, 0xFAFFu}, {0xFE10u, 0xFE6Fu},
        {0xFF01u, 0xFF60u}, {0xFFE0u, 0xFFE6u}, {0x1F300u, 0x1FAFFu},
    }};
    return stdr::any_of(k_wide_ranges, [codepoint](const std::pair<std::uint32_t, std::uint32_t> & range) noexcept {
        return in_codepoint_range(codepoint, range.first, range.second);
    });
}

constexpr bool is_zero_width_codepoint(std::uint32_t codepoint) noexcept
{
    return in_codepoint_range(codepoint, 0x0300u, 0x036Fu) or in_codepoint_range(codepoint, 0xFE00u, 0xFE0Fu) or codepoint == 0x200Du;
}

constexpr int codepoint_width(std::uint32_t codepoint) noexcept
{
    if (codepoint == '\r' or codepoint == '\n' or is_zero_width_codepoint(codepoint)) { return 0; }
    return 1 + static_cast<int>(is_wide_codepoint(codepoint));
}

constexpr Utf8Unit next_utf8_unit(std::string_view text, std::size_t pos) noexcept
{
    const auto lead_byte = static_cast<std::uint8_t>(text[pos]);
    const std::size_t expected_length = details::utf8_lead_length(lead_byte);
    if (expected_length == 1u or pos + expected_length > text.size()) {
        return Utf8Unit {text.substr(pos, 1u), lead_byte, codepoint_width(lead_byte), pos + 1u};
    }
    // Payload mask for 2/3/4-byte lead bytes is (0x7Fu >> expected_length) -> 0x1F, 0x0F, 0x07.
    std::uint32_t codepoint = lead_byte & (0x7Fu >> expected_length);
    for (const std::size_t offset : stdv::iota(std::size_t {1u}, expected_length)) {
        const auto continuation_byte = static_cast<std::uint8_t>(text[pos + offset]);
        if (not details::is_utf8_continuation(continuation_byte)) {
            return Utf8Unit {text.substr(pos, 1u), lead_byte, codepoint_width(lead_byte), pos + 1u};
        }
        codepoint = (codepoint << k_utf8_payload_bits) | (continuation_byte & k_utf8_payload_mask);
    }
    return Utf8Unit {text.substr(pos, expected_length), codepoint, codepoint_width(codepoint), pos + expected_length};
}

constexpr int measure_utf8_columns(std::string_view text) noexcept
{
    int total_columns = 0;
    for (std::size_t pos = 0u; pos < text.size(); ) {
        const Utf8Unit unit = next_utf8_unit(text, pos);
        total_columns += unit.m_width;
        pos = unit.m_next_pos;
    }
    return total_columns;
}

std::string_view format_sgr_fg(std::array<char, k_sgr_buffer_bytes> & sgr_buffer, Rgb color, bool bold) noexcept
{
    details::BoundedWriter writer {sgr_buffer};
    if (bold) { writer.append("\x1b[1;38;2;"); }
    else { writer.append("\x1b[38;2;"); }
    writer.appendUint(color.m_r);
    writer.push_back(';');
    writer.appendUint(color.m_g);
    writer.push_back(';');
    writer.appendUint(color.m_b);
    writer.push_back('m');
    return writer.view();
}

template <typename AppendFn>
void emit_solid_impl(AppendFn && append_fn, std::string_view utf8_text, Rgb color, bool bold)
{
    if (utf8_text.empty()) { return; }
    std::array<char, k_sgr_buffer_bytes> sgr_buffer {};
    append_fn(format_sgr_fg(sgr_buffer, color, bold));
    append_fn(utf8_text);
    append_fn("\x1b[0m");
}

template <typename AppendFn>
void emit_gradient_impl(AppendFn && append_fn, std::string_view utf8_text, std::span<const Rgb> palette_stops, bool bold, double phase_shift, bool wrap)
{
    if (utf8_text.empty()) { return; }
    if (palette_stops.empty()) { append_fn(utf8_text); return; }
    if (palette_stops.size() == 1u) { emit_solid_impl(append_fn, utf8_text, palette_stops[0], bold); return; }
    // Two-pass UTF-8 scan avoids allocating an intermediate Utf8Unit vector.
    const int total_columns = measure_utf8_columns(utf8_text);
    if (total_columns <= 0) { append_fn(utf8_text); return; }
    const double column_denominator = std::max(1.0, static_cast<double>(total_columns));
    double current_column = 0.0;
    Rgb last_color {};
    bool has_color = false;
    bool emitted_any_sgr = false;
    std::array<char, k_sgr_buffer_bytes> sgr_buffer {};
    for (std::size_t pos = 0u; pos < utf8_text.size(); ) {
        const Utf8Unit unit = next_utf8_unit(utf8_text, pos);
        pos = unit.m_next_pos;
        if (unit.m_codepoint == '\r' or unit.m_codepoint == '\n') {
            if (emitted_any_sgr) {
                append_fn("\x1b[0m");
                has_color = false;
                emitted_any_sgr = false;
            }
            append_fn(unit.m_slice);
            continue;
        }
        const double column_center = current_column + static_cast<double>(unit.m_width) * 0.5;
        current_column += static_cast<double>(unit.m_width);
        if (unit.m_codepoint == ' ' or unit.m_codepoint == '\t' or (unit.m_width == 0 and has_color)) {
            append_fn(unit.m_slice);
            continue;
        }
        double position = column_center / column_denominator;
        if (total_columns <= 2) { position = 0.5; }
        const Rgb color = sample_palette(palette_stops, position + phase_shift, wrap);
        if (not has_color or color != last_color) {
            append_fn(format_sgr_fg(sgr_buffer, color, bold));
            last_color = color;
            has_color = true;
            emitted_any_sgr = true;
        }
        append_fn(unit.m_slice);
    }
    if (emitted_any_sgr) { append_fn("\x1b[0m"); }
}

void emit_solid_to_writer(details::BoundedWriter & writer, std::string_view utf8_text, Rgb color, bool bold) noexcept
{
    emit_solid_impl([&writer](std::string_view chunk) noexcept { writer.append(chunk); }, utf8_text, color, bold);
}

void emit_gradient_to_writer(details::BoundedWriter & writer, std::string_view utf8_text, std::span<const Rgb> palette_stops, bool bold, double phase_shift, bool wrap) noexcept
{
    emit_gradient_impl([&writer](std::string_view chunk) noexcept { writer.append(chunk); }, utf8_text, palette_stops, bold, phase_shift, wrap);
}

void emit_solid_to_string(std::string & output_string, std::string_view utf8_text, Rgb color, bool bold)
{
    emit_solid_impl([&output_string](std::string_view chunk) { output_string.append(chunk); }, utf8_text, color, bold);
}

void emit_gradient_to_string(std::string & output_string, std::string_view utf8_text, std::span<const Rgb> palette_stops, bool bold, double phase_shift, bool wrap)
{
    emit_gradient_impl([&output_string](std::string_view chunk) { output_string.append(chunk); }, utf8_text, palette_stops, bold, phase_shift, wrap);
}

} // namespace

} // namespace lcf::log
