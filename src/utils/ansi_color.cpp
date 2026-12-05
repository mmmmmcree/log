#include <log/utils/ansi_color.h>

#include "internal/BoundedWriter.h"
#include "internal/runtime_config.h"

#include <algorithm>
#include <cmath>
#include <string>

namespace lcf::log {

namespace {

Rgb blend_rgb(Rgb lhs, Rgb rhs, double t) noexcept
{
    t = std::clamp(t, 0.0, 1.0);
    const auto lerp_ch = [t](std::uint8_t a, std::uint8_t b) noexcept -> std::uint8_t {
        const double value = static_cast<double>(a) + (static_cast<double>(b) - static_cast<double>(a)) * t;
        return static_cast<std::uint8_t>(std::clamp(std::lround(value), 0L, 255L));
    };
    return Rgb {lerp_ch(lhs.m_r, rhs.m_r), lerp_ch(lhs.m_g, rhs.m_g), lerp_ch(lhs.m_b, rhs.m_b)};
}

struct Utf8Unit
{
    std::string_view m_slice;
    std::uint32_t m_codepoint = 0;
    int m_width = 1;
    std::size_t m_next = 0;
};

bool is_wide_codepoint(std::uint32_t cp) noexcept
{
    return (cp >= 0x1100u and cp <= 0x115Fu)
        or (cp >= 0x2E80u and cp <= 0x303Fu)
        or (cp >= 0x3040u and cp <= 0x33FFu)
        or (cp >= 0x3400u and cp <= 0x4DBFu)
        or (cp >= 0x4E00u and cp <= 0xA4CFu)
        or (cp >= 0xAC00u and cp <= 0xD7AFu)
        or (cp >= 0xF900u and cp <= 0xFAFFu)
        or (cp >= 0xFE10u and cp <= 0xFE6Fu)
        or (cp >= 0xFF01u and cp <= 0xFF60u)
        or (cp >= 0xFFE0u and cp <= 0xFFE6u)
        or (cp >= 0x1F300u and cp <= 0x1FAFFu);
}

bool is_zero_width_codepoint(std::uint32_t cp) noexcept
{
    return (cp >= 0x0300u and cp <= 0x036Fu)
        or (cp >= 0xFE00u and cp <= 0xFE0Fu)
        or cp == 0x200Du;
}

Utf8Unit next_utf8_unit(std::string_view text, std::size_t pos) noexcept
{
    const auto b0 = static_cast<unsigned char>(text[pos]);
    std::size_t len = 1;
    std::uint32_t cp = b0;

    if ((b0 & 0x80u) == 0u) {
        len = 1;
        cp = b0;
    } else if ((b0 & 0xE0u) == 0xC0u and pos + 1 < text.size()) {
        const auto b1 = static_cast<unsigned char>(text[pos + 1]);
        if ((b1 & 0xC0u) == 0x80u) {
            len = 2;
            cp = ((b0 & 0x1Fu) << 6) | (b1 & 0x3Fu);
        }
    } else if ((b0 & 0xF0u) == 0xE0u and pos + 2 < text.size()) {
        const auto b1 = static_cast<unsigned char>(text[pos + 1]);
        const auto b2 = static_cast<unsigned char>(text[pos + 2]);
        if ((b1 & 0xC0u) == 0x80u and (b2 & 0xC0u) == 0x80u) {
            len = 3;
            cp = ((b0 & 0x0Fu) << 12) | ((b1 & 0x3Fu) << 6) | (b2 & 0x3Fu);
        }
    } else if ((b0 & 0xF8u) == 0xF0u and pos + 3 < text.size()) {
        const auto b1 = static_cast<unsigned char>(text[pos + 1]);
        const auto b2 = static_cast<unsigned char>(text[pos + 2]);
        const auto b3 = static_cast<unsigned char>(text[pos + 3]);
        if ((b1 & 0xC0u) == 0x80u and (b2 & 0xC0u) == 0x80u and (b3 & 0xC0u) == 0x80u) {
            len = 4;
            cp = ((b0 & 0x07u) << 18) | ((b1 & 0x3Fu) << 12) | ((b2 & 0x3Fu) << 6) | (b3 & 0x3Fu);
        }
    }

    int width = 1;
    if (cp == '\r' or cp == '\n' or is_zero_width_codepoint(cp)) { width = 0; }
    else if (is_wide_codepoint(cp)) { width = 2; }

    return Utf8Unit {text.substr(pos, len), cp, width, pos + len};
}

int measure_utf8_columns(std::string_view text) noexcept
{
    int total_cols = 0;
    std::size_t pos = 0;
    while (pos < text.size()) {
        const Utf8Unit unit = next_utf8_unit(text, pos);
        total_cols += unit.m_width;
        pos = unit.m_next;
    }
    return total_cols;
}

template <typename SinkFn>
void emit_sgr_fg(SinkFn && append_sv, Rgb color, bool bold) noexcept
{
    char buf[32];
    details::BoundedWriter writer {buf, sizeof(buf)};
    writer.append(bold ? "\x1b[1;38;2;" : "\x1b[38;2;");
    writer.appendUint(color.m_r);
    writer.push_back(';');
    writer.appendUint(color.m_g);
    writer.push_back(';');
    writer.appendUint(color.m_b);
    writer.push_back('m');
    append_sv(writer.view());
}

template <typename SinkFn>
void emit_solid_impl(SinkFn && append_sv, std::string_view utf8_text, Rgb color, bool bold) noexcept
{
    if (utf8_text.empty()) { return; }
    emit_sgr_fg(append_sv, color, bold);
    append_sv(utf8_text);
    append_sv("\x1b[0m");
}

template <typename SinkFn>
void emit_gradient_impl(
    SinkFn && append_sv,
    std::string_view utf8_text,
    std::span<const Rgb> stops,
    bool bold,
    double phase_shift,
    bool wrap) noexcept
{
    if (utf8_text.empty()) { return; }
    if (stops.empty()) { append_sv(utf8_text); return; }
    if (stops.size() == 1) {
        emit_solid_impl(append_sv, utf8_text, stops[0], bold);
        return;
    }

    // Two-pass UTF-8 scan avoids allocating an intermediate Utf8Unit vector.
    const int total_cols = measure_utf8_columns(utf8_text);
    if (total_cols <= 0) { append_sv(utf8_text); return; }

    double col = 0.0;
    Rgb last_color {};
    bool has_color = false;
    bool emitted_any_sgr = false;

    std::size_t pos = 0;
    while (pos < utf8_text.size()) {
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

        if (unit.m_codepoint == ' ' or unit.m_codepoint == '\t') {
            append_sv(unit.m_slice);
            continue;
        }

        if (unit.m_width == 0 and has_color) {
            append_sv(unit.m_slice);
            continue;
        }

        const double denom = std::max(1.0, static_cast<double>(total_cols));
        const double t = total_cols <= 2 ? 0.5 : (center / denom);
        const Rgb color = sample_palette(stops, t + phase_shift, wrap);

        if (not has_color or not (color == last_color)) {
            emit_sgr_fg(append_sv, color, bold);
            last_color = color;
            has_color = true;
            emitted_any_sgr = true;
        }
        append_sv(unit.m_slice);
    }

    if (emitted_any_sgr) { append_sv("\x1b[0m"); }
}

} // namespace

namespace details {

void append_color_ansi_to(BoundedWriter & out, std::string_view utf8_text, Rgb color, bool bold) noexcept
{
    auto sink = [&out](std::string_view sv) noexcept { out.append(sv); };
    emit_solid_impl(sink, utf8_text, color, bold);
}

void append_gradient_ansi_to(
    BoundedWriter & out,
    std::string_view utf8_text,
    std::span<const Rgb> stops,
    bool bold,
    double phase_shift,
    bool wrap) noexcept
{
    auto sink = [&out](std::string_view sv) noexcept { out.append(sv); };
    emit_gradient_impl(sink, utf8_text, stops, bold, phase_shift, wrap);
}

} // namespace details

Rgb sample_palette(std::span<const Rgb> stops, double t, bool wrap) noexcept
{
    if (stops.empty()) { return Rgb {255, 255, 255}; }
    if (stops.size() == 1) { return stops[0]; }

    if (wrap) {
        t = std::fmod(t, 1.0);
        if (t < 0.0) { t += 1.0; }
        if (not (stops.front() == stops.back())) {
            t = t < 0.5 ? (t * 2.0) : (2.0 - t * 2.0);
        }
    } else {
        t = std::clamp(t, 0.0, 1.0);
    }

    const double scaled = t * static_cast<double>(stops.size() - 1);
    const std::size_t idx = std::min(stops.size() - 2, static_cast<std::size_t>(scaled));
    const double frac = scaled - static_cast<double>(idx);
    return blend_rgb(stops[idx], stops[idx + 1], frac);
}

std::string apply_color_ansi(std::string_view utf8_text, Rgb color, bool bold)
{
    if (utf8_text.empty()) { return {}; }
    std::string out;
    out.reserve(utf8_text.size() + 28);
    auto sink = [&out](std::string_view sv) { out.append(sv); };
    emit_solid_impl(sink, utf8_text, color, bold);
    return out;
}

std::string apply_gradient_ansi(
    std::string_view utf8_text,
    std::span<const Rgb> stops,
    bool bold,
    double phase_shift,
    bool wrap)
{
    if (utf8_text.empty()) { return {}; }
    std::string out;
    out.reserve(utf8_text.size() * 6 + 32);
    auto sink = [&out](std::string_view sv) { out.append(sv); };
    emit_gradient_impl(sink, utf8_text, stops, bold, phase_shift, wrap);
    return out;
}

} // namespace lcf::log
