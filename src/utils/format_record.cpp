#include <log/utils/format_record.h>

#include "internal/BoundedWriter.h"
#include "internal/runtime_config.h"
#include "platform/platform.h"

#include <algorithm>
#include <format>
#include <optional>
#include <ranges>
#include <span>
#include <string>
#include <string_view>

namespace lcf::log {

namespace {

namespace stdr = std::ranges;
namespace stdv = std::views;

struct ThemeView
{
    std::span<const Rgb> levelPalette(Level level) const noexcept { return m_level_f(m_owner_p, level); }
    std::span<const Rgb> sectionPalette(SectionKind kind) const noexcept { return m_section_f(m_owner_p, kind); }

    Rgb m_muted;
    Rgb m_text;
    bool m_use_default_text_color;
    bool m_rainbow_quoted_strings;
    std::span<const Rgb> m_rainbow_palette;
    std::span<const Rgb> m_accent_palette;
    const void * m_owner_p;
    std::span<const Rgb> (*m_level_f)(const void *, Level) noexcept;
    std::span<const Rgb> (*m_section_f)(const void *, SectionKind) noexcept;
};

struct SectionFields
{
    SectionKind m_kind;
    bool m_enabled;
    std::string_view m_format;
    SectionColorMode m_color_mode;
    std::span<const Rgb> m_palette;
    bool m_bold;
};

struct SectionSpanView
{
    SectionFields at(std::size_t index, Level level) const noexcept { return m_at_f(m_data_p, index, level); }

    const void * m_data_p = nullptr;
    std::size_t m_count = 0;
    SectionFields (*m_at_f)(const void *, std::size_t, Level) noexcept = nullptr;
};

ThemeView make_theme_view(const Theme & theme) noexcept;
ThemeView make_theme_view(const details::PmrTheme & theme) noexcept;
SectionSpanView make_section_view(std::span<const SectionOptions> sections) noexcept;
SectionSpanView make_section_view(std::span<const details::PmrSectionOptions> sections) noexcept;
std::string_view render_record_into(const Record & record, std::string_view separator, SectionSpanView sections, const ThemeView * theme_p, std::span<char> line_buf, std::span<char> section_buf) noexcept;

} // namespace

namespace details {

std::string_view format_record_plain_into(const Record & record, const PmrFormatOptions & options, std::span<char> line_buf, std::span<char> section_buf) noexcept
{
    const std::string_view sep {options.m_separator.data(), options.m_separator.size()};
    return render_record_into(record, sep, make_section_view(options.m_sections), nullptr, line_buf, section_buf);
}

std::string_view format_record_ansi_into(const Record & record, const PmrFormatOptions & options, const PmrTheme & theme, std::span<char> line_buf, std::span<char> section_buf) noexcept
{
    const std::string_view sep {options.m_separator.data(), options.m_separator.size()};
    const ThemeView theme_view = make_theme_view(theme);
    return render_record_into(record, sep, make_section_view(options.m_sections), &theme_view, line_buf, section_buf);
}

} // namespace details

std::string format_record_plain(const Record & record, const FormatOptions & options)
{
    std::string line_storage(std::max<std::size_t>(config::k_default_max_message_bytes, record.m_message.size() + details::k_section_extra_bytes), '\0');
    std::string sec_storage(std::max<std::size_t>(details::k_section_extra_bytes, record.m_message.size() + 128), '\0');
    const std::string_view rendered = render_record_into(record, options.getSeparator(), make_section_view(options.getSections()), nullptr, line_storage, sec_storage);
    line_storage.resize(rendered.size());
    return line_storage;
}

std::string format_record_ansi(const Record & record, const FormatOptions & options, const Theme & theme)
{
    std::string line_storage(std::max<std::size_t>(config::k_default_max_line_bytes, record.m_message.size() * 24 + config::k_default_max_message_bytes), '\0');
    std::string sec_storage(std::max<std::size_t>(details::k_section_extra_bytes, record.m_message.size() + 128), '\0');
    const ThemeView theme_view = make_theme_view(theme);
    const std::string_view rendered = render_record_into(record, options.getSeparator(), make_section_view(options.getSections()), &theme_view, line_storage, sec_storage);
    line_storage.resize(rendered.size());
    return line_storage;
}

namespace {

constexpr std::string_view basename_of(const char * path) noexcept
{
    if (not path or *path == '\0') { return {}; }
    const std::string_view sv {path};
    const std::size_t pos = sv.find_last_of("/\\");
    return pos == std::string_view::npos ? sv : sv.substr(pos + 1);
}

// Bit-pack 0..2-byte token into (len << 16) | c0 | (c1 << 8); length prevents "" vs "\0" collisions.
constexpr std::uint32_t pack_time_token(std::string_view token) noexcept
{
    if (token.size() > 2u) { return 0xFFFFFFFFu; }
    std::uint32_t key = static_cast<std::uint32_t>(token.size()) << 16u;
    for (const auto [index, ch] : stdv::enumerate(token)) {
        key |= static_cast<std::uint32_t>(static_cast<unsigned char>(ch)) << (static_cast<unsigned>(index) * 8u);
    }
    return key;
}

void append_iso_timestamp(details::BoundedWriter & out, const platform::LocalDateTime & dt) noexcept
{
    out.appendUint(static_cast<std::uint64_t>(dt.m_year), 4);
    out.push_back('-');
    out.appendUint(static_cast<std::uint64_t>(dt.m_month), 2);
    out.push_back('-');
    out.appendUint(static_cast<std::uint64_t>(dt.m_day), 2);
    out.push_back(' ');
    out.appendUint(static_cast<std::uint64_t>(dt.m_hour), 2);
    out.push_back(':');
    out.appendUint(static_cast<std::uint64_t>(dt.m_minute), 2);
    out.push_back(':');
    out.appendUint(static_cast<std::uint64_t>(dt.m_second), 2);
    out.push_back('.');
    out.appendUint(static_cast<std::uint64_t>(dt.m_millisecond), 3);
}

bool append_time_token(details::BoundedWriter & out, std::string_view token, const platform::LocalDateTime & dt) noexcept
{
    switch (pack_time_token(token)) {
        case pack_time_token(""): { append_iso_timestamp(out, dt); } break;
        case pack_time_token("Y"): { out.appendUint(static_cast<std::uint64_t>(dt.m_year), 4); } break;
        case pack_time_token("y"): { out.appendUint(static_cast<std::uint64_t>(dt.m_year % 100), 2); } break;
        case pack_time_token("m"): { out.appendUint(static_cast<std::uint64_t>(dt.m_month), 2); } break;
        case pack_time_token("d"): { out.appendUint(static_cast<std::uint64_t>(dt.m_day), 2); } break;
        case pack_time_token("H"): { out.appendUint(static_cast<std::uint64_t>(dt.m_hour), 2); } break;
        case pack_time_token("M"): { out.appendUint(static_cast<std::uint64_t>(dt.m_minute), 2); } break;
        case pack_time_token("S"): { out.appendUint(static_cast<std::uint64_t>(dt.m_second), 2); } break;
        case pack_time_token("ms"): { out.appendUint(static_cast<std::uint64_t>(dt.m_millisecond), 3); } break;
        default: { return false; }
    }
    return true;
}

std::string_view render_timestamp_into(details::BoundedWriter & out, std::string_view pattern, Record::clock_t::time_point tp) noexcept
{
    const auto dt = platform::to_local_time(tp);
    if (pattern.empty()) { pattern = SectionOptions::default_format_for(SectionKind::eTimestamp); }
    for (std::size_t i = 0; i < pattern.size(); ) {
        const char ch = pattern[i];
        const bool is_escaped_brace = (ch == '{' or ch == '}') and i + 1 < pattern.size() and pattern[i + 1] == ch;
        if (is_escaped_brace) {
            out.push_back(ch);
            i += 2;
            continue;
        }
        const std::size_t close = (ch == '{') ? pattern.find('}', i + 1) : std::string_view::npos;
        if (close == std::string_view::npos) {
            out.push_back(ch);
            ++i;
            continue;
        }
        const std::string_view token = pattern.substr(i + 1, close - i - 1);
        if (not append_time_token(out, token, dt)) { out.append(pattern.substr(i, close - i + 1)); }
        i = close + 1;
    }
    out.trimToUtf8Boundary();
    return out.view();
}

std::string_view safe_vformat_into(details::BoundedWriter & out, std::string_view pattern, std::string_view fallback_pattern, std::format_args args) noexcept
{
    const std::string_view active = pattern.empty() ? fallback_pattern : pattern;
    try {
        std::vformat_to(details::BoundedWriterIter {&out}, active, args);
    } catch (...) {
        out.reset();
        try { std::vformat_to(details::BoundedWriterIter {&out}, fallback_pattern, args); }
        catch (...) { out.reset(); }
    }
    out.trimToUtf8Boundary();
    return out.view();
}

std::string_view render_thread_id_into(details::BoundedWriter & scratch, std::string_view fmt, std::uint64_t tid) noexcept
{
    if (tid == 0) { return {}; }
    const auto def = SectionOptions::default_format_for(SectionKind::eThreadId);
    if (fmt.empty() or fmt == def) {
        scratch.append("[tid:");
        scratch.appendUint(tid);
        scratch.push_back(']');
        return scratch.view();
    }
    return safe_vformat_into(scratch, fmt, def, std::make_format_args(tid));
}

std::string_view render_logger_name_into(details::BoundedWriter & scratch, std::string_view fmt, std::string_view name) noexcept
{
    if (name.empty()) { return {}; }
    const auto def = SectionOptions::default_format_for(SectionKind::eLoggerName);
    if (fmt.empty() or fmt == def) {
        scratch.push_back('[');
        scratch.append(name);
        scratch.push_back(']');
        scratch.trimToUtf8Boundary();
        return scratch.view();
    }
    return safe_vformat_into(scratch, fmt, def, std::make_format_args(name));
}

std::string_view render_level_into(details::BoundedWriter & scratch, std::string_view fmt, Level level) noexcept
{
    const std::string_view full = level_name(level);
    const auto def = SectionOptions::default_format_for(SectionKind::eLevel);
    if (fmt.empty() or fmt == def) {
        scratch.push_back('[');
        scratch.append(full);
        if (full.size() < 5) { scratch.appendRepeat(' ', 5 - full.size()); }
        scratch.push_back(']');
        return scratch.view();
    }
    const std::string_view short_name = level_short_name(level);
    return safe_vformat_into(scratch, fmt, def, std::make_format_args(full, short_name));
}

std::string_view render_message_into(details::BoundedWriter & scratch, std::string_view fmt, std::string_view message) noexcept
{
    if (fmt.empty() or fmt == "{}") { return message; }
    return safe_vformat_into(scratch, fmt, SectionOptions::default_format_for(SectionKind::eMessage), std::make_format_args(message));
}

std::string_view render_source_location_into(details::BoundedWriter & scratch, std::string_view fmt, std::source_location loc) noexcept
{
    const std::string_view base = basename_of(loc.file_name());
    if (base.empty()) { return {}; }
    const auto line = loc.line();
    const auto def = SectionOptions::default_format_for(SectionKind::eSourceLocation);
    if (fmt.empty() or fmt == def) {
        scratch.push_back('(');
        scratch.append(base);
        scratch.push_back(':');
        scratch.appendUint(static_cast<std::uint64_t>(line));
        scratch.push_back(')');
        scratch.trimToUtf8Boundary();
        return scratch.view();
    }
    const std::string_view full_path = loc.file_name() ? std::string_view {loc.file_name()} : std::string_view {};
    const std::string_view func = loc.function_name() ? std::string_view {loc.function_name()} : std::string_view {};
    const auto col = loc.column();
    return safe_vformat_into(scratch, fmt, def, std::make_format_args(base, line, full_path, func, col));
}

std::string_view render_section_text_into(const Record & record, SectionKind kind, std::string_view fmt, details::BoundedWriter & scratch) noexcept
{
    scratch.reset();
    switch (kind) {
        case SectionKind::eTimestamp: { return render_timestamp_into(scratch, fmt, record.m_timestamp); }
        case SectionKind::eThreadId: { return render_thread_id_into(scratch, fmt, record.m_thread_id); }
        case SectionKind::eLoggerName: { return render_logger_name_into(scratch, fmt, record.m_logger_name); }
        case SectionKind::eLevel: { return render_level_into(scratch, fmt, record.m_level); }
        case SectionKind::eMessage: { return render_message_into(scratch, fmt, record.m_message); }
        case SectionKind::eSourceLocation: { return render_source_location_into(scratch, fmt, record.m_location); }
        case SectionKind::eLiteral: { return fmt; }
    }
    return {};
}

void append_bold_plain(details::BoundedWriter & out, std::string_view text, bool bold) noexcept
{
    if (text.empty()) { return; }
    if (not bold) { out.append(text); return; }
    out.append("\x1b[1m");
    out.append(text);
    out.append("\x1b[0m");
}

void append_with_optional_color(details::BoundedWriter & out, std::string_view text, std::optional<Rgb> color, bool bold) noexcept
{
    if (text.empty()) { return; }
    if (color.has_value()) { details::append_color_ansi_to(out, text, *color, bold); }
    else { append_bold_plain(out, text, bold); }
}

std::size_t find_closing_quote(std::string_view text, std::size_t open) noexcept
{
    bool escaped = false;
    for (const std::size_t pos : stdv::iota(open + 1u, text.size())) {
        const char ch = text[pos];
        if (escaped) { escaped = false; continue; }
        if (ch == '\\') { escaped = true; continue; }
        if (ch == '"') { return pos; }
    }
    return std::string_view::npos;
}

void append_quoted_rainbow(details::BoundedWriter & out, std::string_view text, std::span<const Rgb> rainbow_palette, std::optional<Rgb> base_color, bool bold) noexcept
{
    for (std::size_t cursor = 0; cursor < text.size(); ) {
        const std::size_t open = text.find('"', cursor);
        if (open == std::string_view::npos) { append_with_optional_color(out, text.substr(cursor), base_color, bold); break; }
        const std::size_t close = find_closing_quote(text, open);
        if (close == std::string_view::npos) { append_with_optional_color(out, text.substr(cursor), base_color, bold); break; }
        append_with_optional_color(out, text.substr(cursor, open - cursor), base_color, bold);
        details::append_gradient_ansi_to(out, text.substr(open, close - open + 1), rainbow_palette, bold);
        cursor = close + 1;
    }
}

void append_palette_or_plain(details::BoundedWriter & out, std::string_view text, std::span<const Rgb> palette, bool bold) noexcept
{
    if (not palette.empty()) { details::append_gradient_ansi_to(out, text, palette, bold); }
    else { append_bold_plain(out, text, bold); }
}

std::optional<Rgb> first_color_of(std::span<const Rgb> palette) noexcept
{
    return palette.empty() ? std::nullopt : std::optional<Rgb> {palette.front()};
}

void append_text_with_optional_quoted_rainbow(details::BoundedWriter & out, std::string_view text, std::optional<Rgb> base_color, bool bold, const ThemeView & theme) noexcept
{
    if (theme.m_rainbow_quoted_strings and not theme.m_rainbow_palette.empty()) {
        append_quoted_rainbow(out, text, theme.m_rainbow_palette, base_color, bold);
    } else {
        append_with_optional_color(out, text, base_color, bold);
    }
}

std::span<const Rgb> resolve_override_palette(const Record & record, const ThemeView & theme) noexcept
{
    if (not record.m_custom_palette.empty()) { return record.m_custom_palette; }
    switch (record.m_style) {
        case TextStyle::eDefault: { return {}; }
        case TextStyle::eRainbow: { return theme.m_rainbow_palette; }
        case TextStyle::eAccent: { return theme.m_accent_palette; }
    }
    return {};
}

void append_auto_message_ansi_to(details::BoundedWriter & out, std::string_view text, bool bold, const ThemeView & theme) noexcept
{
    const auto theme_msg_palette = theme.sectionPalette(SectionKind::eMessage);
    if (theme_msg_palette.size() > 1) { details::append_gradient_ansi_to(out, text, theme_msg_palette, bold); return; }
    std::optional<Rgb> base_color = first_color_of(theme_msg_palette);
    if (not base_color.has_value() and not theme.m_use_default_text_color) { base_color = theme.m_text; }
    append_text_with_optional_quoted_rainbow(out, text, base_color, bold, theme);
}

void append_auto_section_ansi_to(details::BoundedWriter & out, std::string_view text, Level level, SectionKind kind, bool bold, const ThemeView & theme) noexcept
{
    if (kind == SectionKind::eLevel) { append_palette_or_plain(out, text, theme.levelPalette(level), bold); return; }
    const auto theme_pal = theme.sectionPalette(kind);
    if (not theme_pal.empty()) { details::append_gradient_ansi_to(out, text, theme_pal, bold); }
    else { details::append_color_ansi_to(out, text, theme.m_muted, bold); }
}

void append_message_ansi_to(details::BoundedWriter & out, std::string_view text, const Record & record, SectionColorMode color_mode, std::span<const Rgb> section_palette, bool bold, const ThemeView & theme) noexcept
{
    // Priority: per-call NTTP custom stops > per-call NTTP TextStyle > section color config > Theme default.
    if (const auto override_pal = resolve_override_palette(record, theme); not override_pal.empty()) {
        details::append_gradient_ansi_to(out, text, override_pal, bold);
        return;
    }
    switch (color_mode) {
        case SectionColorMode::eAuto: { append_auto_message_ansi_to(out, text, bold, theme); } break;
        case SectionColorMode::eTerminalDefault: { append_bold_plain(out, text, bold); } break;
        case SectionColorMode::eSolid: { append_text_with_optional_quoted_rainbow(out, text, first_color_of(section_palette), bold, theme); } break;
        case SectionColorMode::eGradient: { append_palette_or_plain(out, text, section_palette, bold); } break;
        case SectionColorMode::eLevelPalette: { append_palette_or_plain(out, text, theme.levelPalette(record.m_level), bold); } break;
        case SectionColorMode::eRainbow: { append_palette_or_plain(out, text, theme.m_rainbow_palette, bold); } break;
        case SectionColorMode::eAccent: { append_palette_or_plain(out, text, theme.m_accent_palette, bold); } break;
    }
}

void append_section_ansi_to(details::BoundedWriter & out, std::string_view text, const Record & record, SectionKind kind, SectionColorMode color_mode, std::span<const Rgb> section_palette, bool bold, const ThemeView & theme) noexcept
{
    if (kind == SectionKind::eMessage) { append_message_ansi_to(out, text, record, color_mode, section_palette, bold, theme); return; }
    switch (color_mode) {
        case SectionColorMode::eAuto: { append_auto_section_ansi_to(out, text, record.m_level, kind, bold, theme); } break;
        case SectionColorMode::eTerminalDefault: { append_bold_plain(out, text, bold); } break;
        case SectionColorMode::eSolid: { append_palette_or_plain(out, text, section_palette, bold); } break;
        case SectionColorMode::eGradient: { append_palette_or_plain(out, text, section_palette, bold); } break;
        case SectionColorMode::eLevelPalette: { append_palette_or_plain(out, text, theme.levelPalette(record.m_level), bold); } break;
        case SectionColorMode::eRainbow: { append_palette_or_plain(out, text, theme.m_rainbow_palette, bold); } break;
        case SectionColorMode::eAccent: { append_palette_or_plain(out, text, theme.m_accent_palette, bold); } break;
    }
}

std::string_view finalize_line_buffer(std::span<char> full_buf, details::BoundedWriter & body_writer, bool ansi_mode) noexcept
{
    if (full_buf.empty()) { return {}; }
    if (body_writer.isTruncated()) { body_writer.trimToUtf8Boundary(); }
    std::size_t len = body_writer.size();
    if (ansi_mode and body_writer.isTruncated() and len + 5 <= full_buf.size()) {
        constexpr std::string_view k_sgr_reset = "\x1b[0m";
        stdr::copy(k_sgr_reset, full_buf.data() + len);
        len += k_sgr_reset.size();
    }
    if (len < full_buf.size()) { full_buf[len++] = '\n'; }
    else { full_buf[full_buf.size() - 1] = '\n'; len = full_buf.size(); }
    return {full_buf.data(), len};
}

ThemeView make_theme_view(const Theme & theme) noexcept
{
    return ThemeView {
        .m_muted = theme.getMutedColor(),
        .m_text = theme.getTextColor(),
        .m_use_default_text_color = theme.isUsingDefaultTextColor(),
        .m_rainbow_quoted_strings = theme.hasRainbowQuotedStrings(),
        .m_rainbow_palette = theme.getRainbowPalette(),
        .m_accent_palette = theme.getAccentPalette(),
        .m_owner_p = &theme,
        .m_level_f = [](const void * p, Level l) noexcept { return static_cast<const Theme *>(p)->getLevelPalette(l); },
        .m_section_f = [](const void * p, SectionKind k) noexcept { return static_cast<const Theme *>(p)->getSectionPalette(k); },
    };
}

ThemeView make_theme_view(const details::PmrTheme & theme) noexcept
{
    return ThemeView {
        .m_muted = theme.m_muted,
        .m_text = theme.m_text,
        .m_use_default_text_color = theme.m_use_default_text_color,
        .m_rainbow_quoted_strings = theme.m_rainbow_quoted_strings,
        .m_rainbow_palette = theme.m_rainbow_palette,
        .m_accent_palette = theme.m_accent_palette,
        .m_owner_p = &theme,
        .m_level_f = [](const void * p, Level l) noexcept { return static_cast<const details::PmrTheme *>(p)->getLevelPalette(l); },
        .m_section_f = [](const void * p, SectionKind k) noexcept { return static_cast<const details::PmrTheme *>(p)->getSectionPalette(k); },
    };
}

SectionSpanView make_section_view(std::span<const SectionOptions> sections) noexcept
{
    return SectionSpanView {
        .m_data_p = sections.data(),
        .m_count = sections.size(),
        .m_at_f = [](const void * p, std::size_t i, Level level) noexcept {
            const auto & s = static_cast<const SectionOptions *>(p)[i];
            return SectionFields {s.getKind(), s.isEnabled(), s.getFormat(), s.getColorMode(), s.getPalette(), s.isBoldFor(level)};
        },
    };
}

SectionSpanView make_section_view(std::span<const details::PmrSectionOptions> sections) noexcept
{
    return SectionSpanView {
        .m_data_p = sections.data(),
        .m_count = sections.size(),
        .m_at_f = [](const void * p, std::size_t i, Level level) noexcept {
            const auto & s = static_cast<const details::PmrSectionOptions *>(p)[i];
            return SectionFields {s.m_kind, s.isEnabled(), {s.m_format.data(), s.m_format.size()}, s.m_color_mode, s.m_palette, s.isBoldFor(level)};
        },
    };
}

std::string_view render_record_into(const Record & record, std::string_view separator, SectionSpanView sections, const ThemeView * theme_p, std::span<char> line_buf, std::span<char> section_buf) noexcept
{
    if (line_buf.empty()) { return {}; }
    const bool ansi_mode = theme_p != nullptr;
    // Reserve tail bytes for "\n" (plain) or "\x1b[0m\n" (ANSI truncation safety).
    const std::size_t reserve_tail = ansi_mode ? 5u : 1u;
    const std::size_t body_cap = line_buf.size() > reserve_tail ? line_buf.size() - reserve_tail : 0;
    details::BoundedWriter out {line_buf.data(), body_cap};
    details::BoundedWriter scratch {section_buf};
    bool has_emitted = false;
    bool saw_message = false;
    for (const std::size_t i : stdv::iota(std::size_t {0u}, sections.m_count)) {
        const SectionFields sec = sections.at(i, record.m_level);
        if (sec.m_kind == SectionKind::eMessage) { saw_message = true; }
        if (not sec.m_enabled) { continue; }
        const std::string_view text = render_section_text_into(record, sec.m_kind, sec.m_format, scratch);
        if (text.empty()) { continue; }
        if (has_emitted and not separator.empty()) { out.append(separator); }
        if (ansi_mode) { append_section_ansi_to(out, text, record, sec.m_kind, sec.m_color_mode, sec.m_palette, sec.m_bold, *theme_p); }
        else { out.append(text); }
        has_emitted = true;
    }
    if (not saw_message and not record.m_message.empty()) {
        if (has_emitted and not separator.empty()) { out.append(separator); }
        if (ansi_mode) { append_message_ansi_to(out, record.m_message, record, SectionColorMode::eAuto, {}, false, *theme_p); }
        else { out.append(record.m_message); }
    }
    return finalize_line_buffer(line_buf, out, ansi_mode);
}

} // namespace

} // namespace lcf::log
