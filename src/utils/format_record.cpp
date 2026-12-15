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
    std::span<const Rgb> levelPalette(Level level) const noexcept { return m_level_palette_fn(m_owner_p, level); }
    std::span<const Rgb> sectionPalette(SectionKind kind) const noexcept { return m_section_palette_fn(m_owner_p, kind); }

    Rgb m_muted_color;
    Rgb m_text_color;
    bool m_use_default_text_color;
    bool m_rainbow_quoted_strings;
    std::span<const Rgb> m_rainbow_palette;
    std::span<const Rgb> m_accent_palette;
    const void * m_owner_p;
    std::span<const Rgb> (*m_level_palette_fn)(const void *, Level) noexcept;
    std::span<const Rgb> (*m_section_palette_fn)(const void *, SectionKind) noexcept;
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
    SectionFields at(std::size_t index, Level level) const noexcept { return m_at_fn(m_data_p, index, level); }

    const void * m_data_p = nullptr;
    std::size_t m_count = 0;
    SectionFields (*m_at_fn)(const void *, std::size_t, Level) noexcept = nullptr;
};

ThemeView make_theme_view(const Theme & theme) noexcept;
ThemeView make_theme_view(const details::PmrTheme & theme) noexcept;
SectionSpanView make_section_view(std::span<const SectionOptions> sections) noexcept;
SectionSpanView make_section_view(std::span<const details::PmrSectionOptions> sections) noexcept;
std::string_view render_record_into(const Record & record, std::string_view separator, SectionSpanView section_view, const ThemeView * theme_view_p, std::span<char> line_buffer, std::span<char> section_buffer) noexcept;

} // namespace

namespace details {

std::string_view format_record_plain_into(const Record & record, const PmrFormatOptions & format_options, std::span<char> line_buffer, std::span<char> section_buffer) noexcept
{
    return render_record_into(record, format_options.m_separator, make_section_view(format_options.m_sections), nullptr, line_buffer, section_buffer);
}

std::string_view format_record_ansi_into(const Record & record, const PmrFormatOptions & format_options, const PmrTheme & theme, std::span<char> line_buffer, std::span<char> section_buffer) noexcept
{
    const ThemeView theme_view = make_theme_view(theme);
    return render_record_into(record, format_options.m_separator, make_section_view(format_options.m_sections), &theme_view, line_buffer, section_buffer);
}

} // namespace details

std::string format_record_plain(const Record & record, const FormatOptions & format_options)
{
    std::string line_buffer(std::max<std::size_t>(config::k_default_max_message_bytes, record.m_message.size() + details::k_section_extra_bytes), '\0');
    std::string section_buffer(std::max<std::size_t>(details::k_section_extra_bytes, record.m_message.size() + 128u), '\0');
    const std::string_view rendered_line = render_record_into(record, format_options.getSeparator(), make_section_view(format_options.getSections()), nullptr, line_buffer, section_buffer);
    line_buffer.resize(rendered_line.size());
    return line_buffer;
}

std::string format_record_ansi(const Record & record, const FormatOptions & format_options, const Theme & theme)
{
    std::string line_buffer(std::max<std::size_t>(config::k_default_max_line_bytes, record.m_message.size() * 24u + config::k_default_max_message_bytes), '\0');
    std::string section_buffer(std::max<std::size_t>(details::k_section_extra_bytes, record.m_message.size() + 128u), '\0');
    const ThemeView theme_view = make_theme_view(theme);
    const std::string_view rendered_line = render_record_into(record, format_options.getSeparator(), make_section_view(format_options.getSections()), &theme_view, line_buffer, section_buffer);
    line_buffer.resize(rendered_line.size());
    return line_buffer;
}

namespace {

constexpr std::string_view basename_of(const char * file_path_p) noexcept
{
    if (not file_path_p or *file_path_p == '\0') { return {}; }
    const std::string_view path_sv {file_path_p};
    const std::size_t separator_pos = path_sv.find_last_of("/\\");
    if (separator_pos == std::string_view::npos) { return path_sv; }
    return path_sv.substr(separator_pos + 1u);
}

// Bit-pack 0..2-byte token into (len << 16) | c0 | (c1 << 8); length prevents "" vs "\0" collisions.
constexpr std::uint32_t pack_time_token(std::string_view token) noexcept
{
    if (token.size() > 2u) { return 0xFFFFFFFFu; }
    std::uint32_t packed_key = static_cast<std::uint32_t>(token.size()) << 16u;
    for (const std::size_t index : stdv::iota(std::size_t {0u}, token.size())) {
        packed_key |= static_cast<std::uint32_t>(static_cast<unsigned char>(token[index])) << (static_cast<unsigned>(index) * 8u);
    }
    return packed_key;
}

void append_iso_timestamp(details::BoundedWriter & writer, const platform::LocalDateTime & local_time) noexcept
{
    writer.appendUint(static_cast<std::uint64_t>(local_time.m_year), 4u);
    writer.push_back('-');
    writer.appendUint(static_cast<std::uint64_t>(local_time.m_month), 2u);
    writer.push_back('-');
    writer.appendUint(static_cast<std::uint64_t>(local_time.m_day), 2u);
    writer.push_back(' ');
    writer.appendUint(static_cast<std::uint64_t>(local_time.m_hour), 2u);
    writer.push_back(':');
    writer.appendUint(static_cast<std::uint64_t>(local_time.m_minute), 2u);
    writer.push_back(':');
    writer.appendUint(static_cast<std::uint64_t>(local_time.m_second), 2u);
    writer.push_back('.');
    writer.appendUint(static_cast<std::uint64_t>(local_time.m_millisecond), 3u);
}

bool append_time_token(details::BoundedWriter & writer, std::string_view token, const platform::LocalDateTime & local_time) noexcept
{
    switch (pack_time_token(token)) {
        case pack_time_token(""): { append_iso_timestamp(writer, local_time); } break;
        case pack_time_token("Y"): { writer.appendUint(static_cast<std::uint64_t>(local_time.m_year), 4u); } break;
        case pack_time_token("y"): { writer.appendUint(static_cast<std::uint64_t>(local_time.m_year % 100), 2u); } break;
        case pack_time_token("m"): { writer.appendUint(static_cast<std::uint64_t>(local_time.m_month), 2u); } break;
        case pack_time_token("d"): { writer.appendUint(static_cast<std::uint64_t>(local_time.m_day), 2u); } break;
        case pack_time_token("H"): { writer.appendUint(static_cast<std::uint64_t>(local_time.m_hour), 2u); } break;
        case pack_time_token("M"): { writer.appendUint(static_cast<std::uint64_t>(local_time.m_minute), 2u); } break;
        case pack_time_token("S"): { writer.appendUint(static_cast<std::uint64_t>(local_time.m_second), 2u); } break;
        case pack_time_token("ms"): { writer.appendUint(static_cast<std::uint64_t>(local_time.m_millisecond), 3u); } break;
        default: { return false; }
    }
    return true;
}

std::string_view render_timestamp_into(details::BoundedWriter & writer, std::string_view pattern, Record::clock_t::time_point timestamp) noexcept
{
    const platform::LocalDateTime local_time = platform::to_local_time(timestamp);
    if (pattern.empty()) { pattern = SectionOptions::default_format_for(SectionKind::eTimestamp); }
    for (std::size_t pos = 0u; pos < pattern.size(); ) {
        const char ch = pattern[pos];
        const bool is_escaped_brace = (ch == '{' or ch == '}') and pos + 1u < pattern.size() and pattern[pos + 1u] == ch;
        if (is_escaped_brace) {
            writer.push_back(ch);
            pos += 2u;
            continue;
        }
        std::size_t close_pos = std::string_view::npos;
        if (ch == '{') { close_pos = pattern.find('}', pos + 1u); }
        if (close_pos == std::string_view::npos) {
            writer.push_back(ch);
            ++pos;
            continue;
        }
        const std::string_view token = pattern.substr(pos + 1u, close_pos - pos - 1u);
        if (not append_time_token(writer, token, local_time)) { writer.append(pattern.substr(pos, close_pos - pos + 1u)); }
        pos = close_pos + 1u;
    }
    writer.trimToUtf8Boundary();
    return writer.view();
}

std::string_view safe_vformat_into(details::BoundedWriter & writer, std::string_view pattern, std::string_view fallback_pattern, std::format_args args) noexcept
{
    std::string_view active_pattern = pattern;
    if (active_pattern.empty()) { active_pattern = fallback_pattern; }
    try {
        std::vformat_to(details::BoundedWriterIterator {&writer}, active_pattern, args);
    } catch (...) {
        writer.reset();
        try { std::vformat_to(details::BoundedWriterIterator {&writer}, fallback_pattern, args); }
        catch (...) { writer.reset(); }
    }
    writer.trimToUtf8Boundary();
    return writer.view();
}

std::string_view render_thread_id_into(details::BoundedWriter & writer, std::string_view format_pattern, std::uint64_t thread_id) noexcept
{
    if (thread_id == 0u) { return {}; }
    const std::string_view default_format = SectionOptions::default_format_for(SectionKind::eThreadId);
    if (format_pattern.empty() or format_pattern == default_format) {
        writer.append("[tid:");
        writer.appendUint(thread_id);
        writer.push_back(']');
        return writer.view();
    }
    return safe_vformat_into(writer, format_pattern, default_format, std::make_format_args(thread_id));
}

std::string_view render_logger_name_into(details::BoundedWriter & writer, std::string_view format_pattern, std::string_view logger_name) noexcept
{
    if (logger_name.empty()) { return {}; }
    const std::string_view default_format = SectionOptions::default_format_for(SectionKind::eLoggerName);
    if (format_pattern.empty() or format_pattern == default_format) {
        writer.push_back('[');
        writer.append(logger_name);
        writer.push_back(']');
        writer.trimToUtf8Boundary();
        return writer.view();
    }
    return safe_vformat_into(writer, format_pattern, default_format, std::make_format_args(logger_name));
}

std::string_view render_level_into(details::BoundedWriter & writer, std::string_view format_pattern, Level level) noexcept
{
    const std::string_view full_name = level_name(level);
    const std::string_view default_format = SectionOptions::default_format_for(SectionKind::eLevel);
    if (format_pattern.empty() or format_pattern == default_format) {
        writer.push_back('[');
        writer.append(full_name);
        if (full_name.size() < 5u) { writer.appendRepeat(' ', 5u - full_name.size()); }
        writer.push_back(']');
        return writer.view();
    }
    const std::string_view short_name = level_short_name(level);
    return safe_vformat_into(writer, format_pattern, default_format, std::make_format_args(full_name, short_name));
}

std::string_view render_message_into(details::BoundedWriter & writer, std::string_view format_pattern, std::string_view message) noexcept
{
    if (format_pattern.empty() or format_pattern == "{}") { return message; }
    return safe_vformat_into(writer, format_pattern, SectionOptions::default_format_for(SectionKind::eMessage), std::make_format_args(message));
}

std::string_view render_source_location_into(details::BoundedWriter & writer, std::string_view format_pattern, std::source_location location) noexcept
{
    const std::string_view file_name = basename_of(location.file_name());
    if (file_name.empty()) { return {}; }
    const auto line_number = location.line();
    const std::string_view default_format = SectionOptions::default_format_for(SectionKind::eSourceLocation);
    if (format_pattern.empty() or format_pattern == default_format) {
        writer.push_back('(');
        writer.append(file_name);
        writer.push_back(':');
        writer.appendUint(static_cast<std::uint64_t>(line_number));
        writer.push_back(')');
        writer.trimToUtf8Boundary();
        return writer.view();
    }
    std::string_view full_path {};
    if (location.file_name()) { full_path = location.file_name(); }
    std::string_view function_name {};
    if (location.function_name()) { function_name = location.function_name(); }
    const auto column_number = location.column();
    return safe_vformat_into(writer, format_pattern, default_format, std::make_format_args(file_name, line_number, full_path, function_name, column_number));
}

std::string_view render_section_text_into(const Record & record, SectionKind kind, std::string_view format_pattern, details::BoundedWriter & writer) noexcept
{
    writer.reset();
    switch (kind) {
        case SectionKind::eTimestamp: { return render_timestamp_into(writer, format_pattern, record.m_timestamp); }
        case SectionKind::eThreadId: { return render_thread_id_into(writer, format_pattern, record.m_thread_id); }
        case SectionKind::eLoggerName: { return render_logger_name_into(writer, format_pattern, record.m_logger_name); }
        case SectionKind::eLevel: { return render_level_into(writer, format_pattern, record.m_level); }
        case SectionKind::eMessage: { return render_message_into(writer, format_pattern, record.m_message); }
        case SectionKind::eSourceLocation: { return render_source_location_into(writer, format_pattern, record.m_location); }
        case SectionKind::eLiteral: { return format_pattern; }
    }
    return {};
}

void append_bold_plain(details::BoundedWriter & writer, std::string_view text, bool bold) noexcept
{
    if (text.empty()) { return; }
    if (not bold) { writer.append(text); return; }
    writer.append("\x1b[1m");
    writer.append(text);
    writer.append("\x1b[0m");
}

void append_with_optional_color(details::BoundedWriter & writer, std::string_view text, std::optional<Rgb> color, bool bold) noexcept
{
    if (text.empty()) { return; }
    if (color.has_value()) { details::append_color_ansi_to(writer, text, *color, bold); }
    else { append_bold_plain(writer, text, bold); }
}

std::size_t find_closing_quote(std::string_view text, std::size_t open_pos) noexcept
{
    bool escaped = false;
    for (const std::size_t pos : stdv::iota(open_pos + 1u, text.size())) {
        const char ch = text[pos];
        if (escaped) { escaped = false; continue; }
        if (ch == '\\') { escaped = true; continue; }
        if (ch == '"') { return pos; }
    }
    return std::string_view::npos;
}

void append_quoted_rainbow(details::BoundedWriter & writer, std::string_view text, std::span<const Rgb> rainbow_palette, std::optional<Rgb> base_color, bool bold) noexcept
{
    for (std::size_t cursor = 0u; cursor < text.size(); ) {
        const std::size_t open_pos = text.find('"', cursor);
        if (open_pos == std::string_view::npos) { append_with_optional_color(writer, text.substr(cursor), base_color, bold); break; }
        const std::size_t close_pos = find_closing_quote(text, open_pos);
        if (close_pos == std::string_view::npos) { append_with_optional_color(writer, text.substr(cursor), base_color, bold); break; }
        append_with_optional_color(writer, text.substr(cursor, open_pos - cursor), base_color, bold);
        details::append_gradient_ansi_to(writer, text.substr(open_pos, close_pos - open_pos + 1u), rainbow_palette, bold);
        cursor = close_pos + 1u;
    }
}

void append_palette_or_plain(details::BoundedWriter & writer, std::string_view text, std::span<const Rgb> palette, bool bold) noexcept
{
    if (not palette.empty()) { details::append_gradient_ansi_to(writer, text, palette, bold); }
    else { append_bold_plain(writer, text, bold); }
}

std::optional<Rgb> first_color_of(std::span<const Rgb> palette) noexcept
{
    if (palette.empty()) { return std::nullopt; }
    return palette.front();
}

void append_text_with_optional_quoted_rainbow(details::BoundedWriter & writer, std::string_view text, std::optional<Rgb> base_color, bool bold, const ThemeView & theme_view) noexcept
{
    if (theme_view.m_rainbow_quoted_strings and not theme_view.m_rainbow_palette.empty()) {
        append_quoted_rainbow(writer, text, theme_view.m_rainbow_palette, base_color, bold);
    } else {
        append_with_optional_color(writer, text, base_color, bold);
    }
}

std::span<const Rgb> resolve_override_palette(const Record & record, const ThemeView & theme_view) noexcept
{
    if (not record.m_custom_palette.empty()) { return record.m_custom_palette; }
    switch (record.m_style) {
        case TextStyle::eDefault: { return {}; }
        case TextStyle::eRainbow: { return theme_view.m_rainbow_palette; }
        case TextStyle::eAccent: { return theme_view.m_accent_palette; }
    }
    return {};
}

void append_auto_message_ansi_to(details::BoundedWriter & writer, std::string_view text, bool bold, const ThemeView & theme_view) noexcept
{
    const std::span<const Rgb> message_palette = theme_view.sectionPalette(SectionKind::eMessage);
    if (message_palette.size() > 1u) { details::append_gradient_ansi_to(writer, text, message_palette, bold); return; }
    std::optional<Rgb> base_color = first_color_of(message_palette);
    if (not base_color.has_value() and not theme_view.m_use_default_text_color) { base_color = theme_view.m_text_color; }
    append_text_with_optional_quoted_rainbow(writer, text, base_color, bold, theme_view);
}

void append_auto_section_ansi_to(details::BoundedWriter & writer, std::string_view text, Level level, SectionKind kind, bool bold, const ThemeView & theme_view) noexcept
{
    if (kind == SectionKind::eLevel) { append_palette_or_plain(writer, text, theme_view.levelPalette(level), bold); return; }
    const std::span<const Rgb> section_palette = theme_view.sectionPalette(kind);
    if (not section_palette.empty()) { details::append_gradient_ansi_to(writer, text, section_palette, bold); }
    else { details::append_color_ansi_to(writer, text, theme_view.m_muted_color, bold); }
}

void append_message_ansi_to(details::BoundedWriter & writer, std::string_view text, const Record & record, SectionColorMode color_mode, std::span<const Rgb> section_palette, bool bold, const ThemeView & theme_view) noexcept
{
    // Priority: per-call NTTP custom stops > per-call NTTP TextStyle > section color config > Theme default.
    if (const std::span<const Rgb> override_palette = resolve_override_palette(record, theme_view); not override_palette.empty()) {
        details::append_gradient_ansi_to(writer, text, override_palette, bold);
        return;
    }
    switch (color_mode) {
        case SectionColorMode::eAuto: { append_auto_message_ansi_to(writer, text, bold, theme_view); } break;
        case SectionColorMode::eTerminalDefault: { append_bold_plain(writer, text, bold); } break;
        case SectionColorMode::eSolid: { append_text_with_optional_quoted_rainbow(writer, text, first_color_of(section_palette), bold, theme_view); } break;
        case SectionColorMode::eGradient: { append_palette_or_plain(writer, text, section_palette, bold); } break;
        case SectionColorMode::eLevelPalette: { append_palette_or_plain(writer, text, theme_view.levelPalette(record.m_level), bold); } break;
        case SectionColorMode::eRainbow: { append_palette_or_plain(writer, text, theme_view.m_rainbow_palette, bold); } break;
        case SectionColorMode::eAccent: { append_palette_or_plain(writer, text, theme_view.m_accent_palette, bold); } break;
    }
}

void append_section_ansi_to(details::BoundedWriter & writer, std::string_view text, const Record & record, SectionKind kind, SectionColorMode color_mode, std::span<const Rgb> section_palette, bool bold, const ThemeView & theme_view) noexcept
{
    if (kind == SectionKind::eMessage) { append_message_ansi_to(writer, text, record, color_mode, section_palette, bold, theme_view); return; }
    switch (color_mode) {
        case SectionColorMode::eAuto: { append_auto_section_ansi_to(writer, text, record.m_level, kind, bold, theme_view); } break;
        case SectionColorMode::eTerminalDefault: { append_bold_plain(writer, text, bold); } break;
        case SectionColorMode::eSolid: { append_palette_or_plain(writer, text, section_palette, bold); } break;
        case SectionColorMode::eGradient: { append_palette_or_plain(writer, text, section_palette, bold); } break;
        case SectionColorMode::eLevelPalette: { append_palette_or_plain(writer, text, theme_view.levelPalette(record.m_level), bold); } break;
        case SectionColorMode::eRainbow: { append_palette_or_plain(writer, text, theme_view.m_rainbow_palette, bold); } break;
        case SectionColorMode::eAccent: { append_palette_or_plain(writer, text, theme_view.m_accent_palette, bold); } break;
    }
}

std::string_view finalize_line_buffer(std::span<char> line_buffer, details::BoundedWriter & body_writer, bool ansi_mode) noexcept
{
    if (line_buffer.empty()) { return {}; }
    if (body_writer.isTruncated()) { body_writer.trimToUtf8Boundary(); }
    std::size_t written_length = body_writer.size();
    if (ansi_mode and body_writer.isTruncated() and written_length + 5u <= line_buffer.size()) {
        constexpr std::string_view k_sgr_reset = "\x1b[0m";
        stdr::copy(k_sgr_reset, line_buffer.data() + written_length);
        written_length += k_sgr_reset.size();
    }
    if (written_length < line_buffer.size()) { line_buffer[written_length++] = '\n'; }
    else { line_buffer[line_buffer.size() - 1u] = '\n'; written_length = line_buffer.size(); }
    return {line_buffer.data(), written_length};
}

ThemeView make_theme_view(const Theme & theme) noexcept
{
    return ThemeView {
        .m_muted_color = theme.getMutedColor(),
        .m_text_color = theme.getTextColor(),
        .m_use_default_text_color = theme.isUsingDefaultTextColor(),
        .m_rainbow_quoted_strings = theme.hasRainbowQuotedStrings(),
        .m_rainbow_palette = theme.getRainbowPalette(),
        .m_accent_palette = theme.getAccentPalette(),
        .m_owner_p = &theme,
        .m_level_palette_fn = [](const void * owner_p, Level level) noexcept { return static_cast<const Theme *>(owner_p)->getLevelPalette(level); },
        .m_section_palette_fn = [](const void * owner_p, SectionKind kind) noexcept { return static_cast<const Theme *>(owner_p)->getSectionPalette(kind); },
    };
}

ThemeView make_theme_view(const details::PmrTheme & theme) noexcept
{
    return ThemeView {
        .m_muted_color = theme.m_muted_color,
        .m_text_color = theme.m_text_color,
        .m_use_default_text_color = theme.m_use_default_text_color,
        .m_rainbow_quoted_strings = theme.m_rainbow_quoted_strings,
        .m_rainbow_palette = theme.m_rainbow_palette,
        .m_accent_palette = theme.m_accent_palette,
        .m_owner_p = &theme,
        .m_level_palette_fn = [](const void * owner_p, Level level) noexcept { return static_cast<const details::PmrTheme *>(owner_p)->getLevelPalette(level); },
        .m_section_palette_fn = [](const void * owner_p, SectionKind kind) noexcept { return static_cast<const details::PmrTheme *>(owner_p)->getSectionPalette(kind); },
    };
}

SectionSpanView make_section_view(std::span<const SectionOptions> sections) noexcept
{
    return SectionSpanView {
        .m_data_p = sections.data(),
        .m_count = sections.size(),
        .m_at_fn = [](const void * data_p, std::size_t index, Level level) noexcept {
            const SectionOptions & section_options = static_cast<const SectionOptions *>(data_p)[index];
            return SectionFields {
                section_options.getKind(), section_options.isEnabled(), section_options.getFormat(),
                section_options.getColorMode(), section_options.getPalette(), section_options.isBoldFor(level)};
        },
    };
}

SectionSpanView make_section_view(std::span<const details::PmrSectionOptions> sections) noexcept
{
    return SectionSpanView {
        .m_data_p = sections.data(),
        .m_count = sections.size(),
        .m_at_fn = [](const void * data_p, std::size_t index, Level level) noexcept {
            const details::PmrSectionOptions & section_options = static_cast<const details::PmrSectionOptions *>(data_p)[index];
            return SectionFields {
                section_options.m_kind, section_options.isEnabled(), section_options.m_format,
                section_options.m_color_mode, section_options.m_palette, section_options.isBoldFor(level)};
        },
    };
}

std::string_view render_record_into(const Record & record, std::string_view separator, SectionSpanView section_view, const ThemeView * theme_view_p, std::span<char> line_buffer, std::span<char> section_buffer) noexcept
{
    if (line_buffer.empty()) { return {}; }
    const bool ansi_mode = theme_view_p != nullptr;
    // Reserve tail bytes for "\n" (plain) or "\x1b[0m\n" (ANSI truncation safety).
    std::size_t reserve_tail = 1u;
    if (ansi_mode) { reserve_tail = 5u; }
    std::size_t body_capacity = 0u;
    if (line_buffer.size() > reserve_tail) { body_capacity = line_buffer.size() - reserve_tail; }
    details::BoundedWriter line_writer {line_buffer.data(), body_capacity};
    details::BoundedWriter section_writer {section_buffer};
    bool has_emitted = false;
    bool saw_message = false;
    for (const std::size_t index : stdv::iota(std::size_t {0u}, section_view.m_count)) {
        const SectionFields section_fields = section_view.at(index, record.m_level);
        if (section_fields.m_kind == SectionKind::eMessage) { saw_message = true; }
        if (not section_fields.m_enabled) { continue; }
        const std::string_view section_text = render_section_text_into(record, section_fields.m_kind, section_fields.m_format, section_writer);
        if (section_text.empty()) { continue; }
        if (has_emitted and not separator.empty()) { line_writer.append(separator); }
        if (ansi_mode) {
            append_section_ansi_to(line_writer, section_text, record, section_fields.m_kind, section_fields.m_color_mode, section_fields.m_palette, section_fields.m_bold, *theme_view_p);
        } else {
            line_writer.append(section_text);
        }
        has_emitted = true;
    }
    if (not saw_message and not record.m_message.empty()) {
        if (has_emitted and not separator.empty()) { line_writer.append(separator); }
        if (ansi_mode) { append_message_ansi_to(line_writer, record.m_message, record, SectionColorMode::eAuto, {}, false, *theme_view_p); }
        else { line_writer.append(record.m_message); }
    }
    return finalize_line_buffer(line_buffer, line_writer, ansi_mode);
}

} // namespace

} // namespace lcf::log
