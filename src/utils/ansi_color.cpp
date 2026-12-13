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
    std::size_t m_next = 0;
};

constexpr std::size_t k_sgr_buffer_bytes = 32u;
constexpr std::uint32_t k_utf8_payload_mask = 0x3Fu;
constexpr unsigned k_utf8_payload_bits = 6u;

Rgb blend_rgb(Rgb lhs, Rgb rhs, double t) noexcept;
double wrap_phase_unit(double t, bool ping_pong) noexcept;
void emit_solid_to_writer(details::BoundedWriter & out, std::string_view utf8_text, Rgb color, bool bold) noexcept;
void emit_gradient_to_writer(details::BoundedWriter & out, std::string_view utf8_text, std::span<const Rgb> stops, bool bold, double phase_shift, bool wrap) noexcept;
void emit_solid_to_string(std::string & out, std::string_view utf8_text, Rgb color, bool bold);
void emit_gradient_to_string(std::string & out, std::string_view utf8_text, std::span<const Rgb> stops, bool bold, double phase_shift, bool wrap);

} // namespace

namespace details {

void append_color_ansi_to(BoundedWriter & out, std::string_view utf8_text, Rgb color, bool bold) noexcept
{
    emit_solid_to_writer(out, utf8_text, color, bold);
}

void append_gradient_ansi_to(BoundedWriter & out, std::string_view utf8_text, std::span<const Rgb> stops, bool bold, double phase_shift, bool wrap) noexcept
{
    emit_gradient_to_writer(out, utf8_text, stops, bold, phase_shift, wrap);
}

} // namespace details

Rgb sample_palette(std::span<const Rgb> stops, double t, bool wrap) noexcept
{
    if (stops.empty()) { return Rgb {255, 255, 255}; }
    if (stops.size() == 1) { return stops[0]; }
    t = wrap ? wrap_phase_unit(t, stops.front() != stops.back()) : std::clamp(t, 0.0, 1.0);
    const double scaled = t * static_cast<double>(stops.size() - 1);
    const std::size_t idx = std::min(stops.size() - 2, static_cast<std::size_t>(scaled));
    return blend_rgb(stops[idx], stops[idx + 1], scaled - static_cast<double>(idx));
}

std::string apply_color_ansi(std::string_view utf8_text, Rgb color, bool bold)
{
    if (utf8_text.empty()) { return {}; }
    std::string out;
    out.reserve(utf8_text.size() + 28);
    emit_solid_to_string(out, utf8_text, color, bold);
    return out;
}

std::string apply_gradient_ansi(std::string_view utf8_text, std::span<const Rgb> stops, bool bold, double phase_shift, bool wrap)
{
    if (utf8_text.empty()) { return {}; }
    std::string out;
    out.reserve(utf8_text.size() * 6 + 32);
    emit_gradient_to_string(out, utf8_text, stops, bold, phase_shift, wrap);
    return out;
}

namespace {

// Periodic phase wrap: t - floor(t) wraps into [0, 1); 1 - |2t - 1| folds into a triangle wave for open palettes.
double wrap_phase_unit(double t, bool ping_pong) noexcept
{
    t -= std::floor(t);
    return ping_pong ? (1.0 - std::abs(2.0 * t - 1.0)) : t;
}

Rgb blend_rgb(Rgb lhs, Rgb rhs, double t) noexcept
{
    t = std::clamp(t, 0.0, 1.0);
    const auto lerp_ch = [t](std::uint8_t a, std::uint8_t b) noexcept -> std::uint8_t {
        const double value = static_cast<double>(a) + (static_cast<double>(b) - static_cast<double>(a)) * t;
        return static_cast<std::uint8_t>(std::clamp(std::lround(value), 0L, 255L));
    };
    return Rgb {lerp_ch(lhs.m_r, rhs.m_r), lerp_ch(lhs.m_g, rhs.m_g), lerp_ch(lhs.m_b, rhs.m_b)};
}

// Unsigned wrap-around range check: tests lo <= cp <= hi in a single unsigned comparison.
constexpr bool in_codepoint_range(std::uint32_t cp, std::uint32_t lo, std::uint32_t hi) noexcept
{
    return (cp - lo) <= (hi - lo);
}

constexpr bool is_wide_codepoint(std::uint32_t cp) noexcept
{
    if (cp < 0x1100u) { return false; }
    constexpr std::array<std::pair<std::uint32_t, std::uint32_t>, 9> k_wide_ranges {{
        {0x1100u, 0x115Fu}, {0x2E80u, 0x4DBFu}, {0x4E00u, 0xA4CFu},
        {0xAC00u, 0xD7AFu}, {0xF900u, 0xFAFFu}, {0xFE10u, 0xFE6Fu},
        {0xFF01u, 0xFF60u}, {0xFFE0u, 0xFFE6u}, {0x1F300u, 0x1FAFFu},
    }};
    return stdr::any_of(k_wide_ranges, [cp](const auto & range) noexcept { return in_codepoint_range(cp, range.first, range.second); });
}

constexpr bool is_zero_width_codepoint(std::uint32_t cp) noexcept
{
    return in_codepoint_range(cp, 0x0300u, 0x036Fu) or in_codepoint_range(cp, 0xFE00u, 0xFE0Fu) or cp == 0x200Du;
}

constexpr int codepoint_width(std::uint32_t cp) noexcept
{
    if (cp == '\r' or cp == '\n' or is_zero_width_codepoint(cp)) { return 0; }
    return 1 + static_cast<int>(is_wide_codepoint(cp));
}

constexpr Utf8Unit next_utf8_unit(std::string_view text, std::size_t pos) noexcept
{
    const auto b0 = static_cast<std::uint8_t>(text[pos]);
    const std::size_t expected = details::utf8_lead_length(b0);
    if (expected == 1u or pos + expected > text.size()) {
        return Utf8Unit {text.substr(pos, 1u), b0, codepoint_width(b0), pos + 1u};
    }
    // Payload mask for 2/3/4-byte lead bytes is (0x7Fu >> expected) -> 0x1F, 0x0F, 0x07.
    std::uint32_t decoded = b0 & (0x7Fu >> expected);
    for (const std::size_t i : stdv::iota(std::size_t {1u}, expected)) {
        const auto bi = static_cast<std::uint8_t>(text[pos + i]);
        if (not details::is_utf8_continuation(bi)) {
            return Utf8Unit {text.substr(pos, 1u), b0, codepoint_width(b0), pos + 1u};
        }
        decoded = (decoded << k_utf8_payload_bits) | (bi & k_utf8_payload_mask);
    }
    return Utf8Unit {text.substr(pos, expected), decoded, codepoint_width(decoded), pos + expected};
}

constexpr int measure_utf8_columns(std::string_view text) noexcept
{
    int total_cols = 0;
    for (std::size_t pos = 0; pos < text.size(); ) {
        const Utf8Unit unit = next_utf8_unit(text, pos);
        total_cols += unit.m_width;
        pos = unit.m_next;
    }
    return total_cols;
}

std::string_view format_sgr_fg(std::array<char, k_sgr_buffer_bytes> & buf, Rgb color, bool bold) noexcept
{
    details::BoundedWriter writer {buf};
    writer.append(bold ? "\x1b[1;38;2;" : "\x1b[38;2;");
    writer.appendUint(color.m_r);
    writer.push_back(';');
    writer.appendUint(color.m_g);
    writer.push_back(';');
    writer.appendUint(color.m_b);
    writer.push_back('m');
    return writer.view();
}

template <typename SinkFn>
void emit_solid_impl(SinkFn && append_sv, std::string_view utf8_text, Rgb color, bool bold)
{
    if (utf8_text.empty()) { return; }
    std::array<char, k_sgr_buffer_bytes> buf {};
    append_sv(format_sgr_fg(buf, color, bold));
    append_sv(utf8_text);
    append_sv("\x1b[0m");
}

template <typename SinkFn>
void emit_gradient_impl(SinkFn && append_sv, std::string_view utf8_text, std::span<const Rgb> stops, bool bold, double phase_shift, bool wrap)
{
    if (utf8_text.empty()) { return; }
    if (stops.empty()) { append_sv(utf8_text); return; }
    if (stops.size() == 1) { emit_solid_impl(append_sv, utf8_text, stops[0], bold); return; }
    // Two-pass UTF-8 scan avoids allocating an intermediate Utf8Unit vector.
    const int total_cols = measure_utf8_columns(utf8_text);
    if (total_cols <= 0) { append_sv(utf8_text); return; }
    const double denom = std::max(1.0, static_cast<double>(total_cols));
    double col = 0.0;
    Rgb last_color {};
    bool has_color = false;
    bool emitted_any_sgr = false;
    std::array<char, k_sgr_buffer_bytes> sgr_buf {};
    for (std::size_t pos = 0; pos < utf8_text.size(); ) {
        const Utf8Unit unit = next_utf8_unit(utf8_text, pos);
        pos = unit.m_next;
        if (unit.m_codepoint == '\r' or unit.m_codepoint == '\n') {
            if (emitted_any_sgr) {
                append_sv("\x1b[0m");
                has_color = false;
                emitted_any_sgr = false;
            }
            append_sv(unit.m_slice);
            continue;
        }
        const double center = col + static_cast<double>(unit.m_width) * 0.5;
        col += static_cast<double>(unit.m_width);
        if (unit.m_codepoint == ' ' or unit.m_codepoint == '\t' or (unit.m_width == 0 and has_color)) {
            append_sv(unit.m_slice);
            continue;
        }
        const double t = total_cols <= 2 ? 0.5 : (center / denom);
        const Rgb color = sample_palette(stops, t + phase_shift, wrap);
        if (not has_color or color != last_color) {
            append_sv(format_sgr_fg(sgr_buf, color, bold));
            last_color = color;
            has_color = true;
            emitted_any_sgr = true;
        }
        append_sv(unit.m_slice);
    }
    if (emitted_any_sgr) { append_sv("\x1b[0m"); }
}

void emit_solid_to_writer(details::BoundedWriter & out, std::string_view utf8_text, Rgb color, bool bold) noexcept
{
    emit_solid_impl([&out](std::string_view sv) noexcept { out.append(sv); }, utf8_text, color, bold);
}

void emit_gradient_to_writer(details::BoundedWriter & out, std::string_view utf8_text, std::span<const Rgb> stops, bool bold, double phase_shift, bool wrap) noexcept
{
    emit_gradient_impl([&out](std::string_view sv) noexcept { out.append(sv); }, utf8_text, stops, bold, phase_shift, wrap);
}

void emit_solid_to_string(std::string & out, std::string_view utf8_text, Rgb color, bool bold)
{
    emit_solid_impl([&out](std::string_view sv) { out.append(sv); }, utf8_text, color, bold);
}

void emit_gradient_to_string(std::string & out, std::string_view utf8_text, std::span<const Rgb> stops, bool bold, double phase_shift, bool wrap)
{
    emit_gradient_impl([&out](std::string_view sv) { out.append(sv); }, utf8_text, stops, bold, phase_shift, wrap);
}

} // namespace

} // namespace lcf::log
