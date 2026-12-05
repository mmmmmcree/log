#include <log/format.h>

#include "internal/bounded_writer.h"
#include "internal/runtime_config.h"
#include "platform/platform.h"

#include <format>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace lcf::log {

namespace {

std::string_view basename_of(const char * path) noexcept
{
    if (not path or *path == '\0') { return {}; }
    const std::string_view sv {path};
    const std::size_t pos = sv.find_last_of("/\\");
    return pos == std::string_view::npos ? sv : sv.substr(pos + 1);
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

std::string_view render_timestamp_into(
    details::BoundedWriter & out,
    std::string_view pattern,
    Record::clock_t::time_point tp) noexcept
{
    const auto dt = platform::to_local_time(tp);
    if (pattern.empty()) { pattern = SectionOptions::default_format_for(SectionKind::eTimestamp); }

    for (std::size_t i = 0; i < pattern.size(); ) {
        if (pattern[i] == '{') {
            if (i + 1 < pattern.size() and pattern[i + 1] == '{') {
                out.push_back('{');
                i += 2;
                continue;
            }
            const std::size_t close = pattern.find('}', i + 1);
            if (close != std::string_view::npos) {
                const std::string_view token = pattern.substr(i + 1, close - i - 1);
                if (token.empty()) {
                    append_iso_timestamp(out, dt);
                } else if (token == "Y") {
                    out.appendUint(static_cast<std::uint64_t>(dt.m_year), 4);
                } else if (token == "y") {
                    out.appendUint(static_cast<std::uint64_t>(dt.m_year % 100), 2);
                } else if (token == "m") {
                    out.appendUint(static_cast<std::uint64_t>(dt.m_month), 2);
                } else if (token == "d") {
                    out.appendUint(static_cast<std::uint64_t>(dt.m_day), 2);
                } else if (token == "H") {
                    out.appendUint(static_cast<std::uint64_t>(dt.m_hour), 2);
                } else if (token == "M") {
                    out.appendUint(static_cast<std::uint64_t>(dt.m_minute), 2);
                } else if (token == "S") {
                    out.appendUint(static_cast<std::uint64_t>(dt.m_second), 2);
                } else if (token == "ms") {
                    out.appendUint(static_cast<std::uint64_t>(dt.m_millisecond), 3);
                } else {
                    out.append(pattern.substr(i, close - i + 1));
                }
                i = close + 1;
                continue;
            }
        } else if (pattern[i] == '}' and i + 1 < pattern.size() and pattern[i + 1] == '}') {
            out.push_back('}');
            i += 2;
            continue;
        }
        out.push_back(pattern[i]);
        ++i;
    }
    out.trimToUtf8Boundary();
    return out.view();
}

std::string_view safe_vformat_into(
    details::BoundedWriter & out,
    std::string_view pattern,
    std::string_view fallback_pattern,
    std::format_args args) noexcept
{
    const std::string_view active = pattern.empty() ? fallback_pattern : pattern;
    try {
        std::vformat_to(details::BoundedWriterIter {&out}, active, args);
    } catch (...) {
        out.reset();
        try {
            std::vformat_to(details::BoundedWriterIter {&out}, fallback_pattern, args);
        } catch (...) {
            out.reset();
        }
    }
    out.trimToUtf8Boundary();
    return out.view();
}

std::string_view render_section_text_into(
    const Record & record,
    SectionKind kind,
    std::string_view fmt,
    details::BoundedWriter & scratch) noexcept
{
    scratch.reset();
    switch (kind) {
        case SectionKind::eTimestamp:
            return render_timestamp_into(scratch, fmt, record.m_timestamp);
        case SectionKind::eThreadId: {
            if (record.m_thread_id == 0) { return {}; }
            const auto def = SectionOptions::default_format_for(SectionKind::eThreadId);
            if (fmt.empty() or fmt == def) {
                scratch.append("[tid:");
                scratch.appendUint(record.m_thread_id);
                scratch.push_back(']');
                return scratch.view();
            }
            const auto tid = record.m_thread_id;
            return safe_vformat_into(scratch, fmt, def, std::make_format_args(tid));
        }
        case SectionKind::eLoggerName: {
            if (record.m_logger_name.empty()) { return {}; }
            const auto def = SectionOptions::default_format_for(SectionKind::eLoggerName);
            if (fmt.empty() or fmt == def) {
                scratch.push_back('[');
                scratch.append(record.m_logger_name);
                scratch.push_back(']');
                scratch.trimToUtf8Boundary();
                return scratch.view();
            }
            const std::string_view name = record.m_logger_name;
            return safe_vformat_into(scratch, fmt, def, std::make_format_args(name));
        }
        case SectionKind::eLevel: {
            const std::string_view full = level_name(record.m_level);
            const auto def = SectionOptions::default_format_for(SectionKind::eLevel);
            if (fmt.empty() or fmt == def) {
                scratch.push_back('[');
                scratch.append(full);
                if (full.size() < 5) { scratch.appendRepeat(' ', 5 - full.size()); }
                scratch.push_back(']');
                return scratch.view();
            }
            const std::string_view short_name = level_short_name(record.m_level);
            return safe_vformat_into(scratch, fmt, def, std::make_format_args(full, short_name));
        }
        case SectionKind::eMessage: {
            if (fmt.empty() or fmt == "{}") { return record.m_message; }
            const std::string_view msg = record.m_message;
            return safe_vformat_into(
                scratch, fmt, SectionOptions::default_format_for(SectionKind::eMessage), std::make_format_args(msg));
        }
        case SectionKind::eSourceLocation: {
            const std::string_view base = basename_of(record.m_location.file_name());
            if (base.empty()) { return {}; }
            const auto line = record.m_location.line();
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
            const std::string_view full_path = record.m_location.file_name()
                ? std::string_view {record.m_location.file_name()}
                : std::string_view {};
            const std::string_view func = record.m_location.function_name()
                ? std::string_view {record.m_location.function_name()}
                : std::string_view {};
            const auto col = record.m_location.column();
            return safe_vformat_into(scratch, fmt, def, std::make_format_args(base, line, full_path, func, col));
        }
        case SectionKind::eLiteral:
            return fmt;
    }
    return {};
}

void append_bold_plain(details::BoundedWriter & out, std::string_view text, bool bold) noexcept
{
    if (text.empty()) { return; }
    if (bold) {
        out.append("\x1b[1m");
        out.append(text);
        out.append("\x1b[0m");
    } else {
        out.append(text);
    }
}

void append_with_optional_color(
    details::BoundedWriter & out,
    std::string_view text,
    std::optional<Rgb> color,
    bool bold) noexcept
{
    if (text.empty()) { return; }
    if (color.has_value()) {
        details::append_color_ansi_to(out, text, *color, bold);
    } else {
        append_bold_plain(out, text, bold);
    }
}

void append_quoted_rainbow(
    details::BoundedWriter & out,
    std::string_view text,
    std::span<const Rgb> rainbow_palette,
    std::optional<Rgb> base_color,
    bool bold) noexcept
{
    std::size_t cursor = 0;
    while (cursor < text.size()) {
        const std::size_t open = text.find('"', cursor);
        if (open == std::string_view::npos) {
            append_with_optional_color(out, text.substr(cursor), base_color, bold);
            break;
        }

        std::size_t close = open + 1;
        bool escaped = false;
        while (close < text.size()) {
            const char ch = text[close];
            if (escaped) { escaped = false; }
            else if (ch == '\\') { escaped = true; }
            else if (ch == '"') { break; }
            ++close;
        }

        if (close >= text.size()) {
            append_with_optional_color(out, text.substr(cursor), base_color, bold);
            break;
        }

        append_with_optional_color(out, text.substr(cursor, open - cursor), base_color, bold);
        const std::string_view quoted = text.substr(open, close - open + 1);
        details::append_gradient_ansi_to(out, quoted, rainbow_palette, bold);
        cursor = close + 1;
    }
}

void append_palette_or_plain(
    details::BoundedWriter & out,
    std::string_view text,
    std::span<const Rgb> palette,
    bool bold) noexcept
{
    if (not palette.empty()) {
        details::append_gradient_ansi_to(out, text, palette, bold);
    } else {
        append_bold_plain(out, text, bold);
    }
}

struct ThemeView
{
    Rgb m_muted;
    Rgb m_text;
    bool m_use_default_text_color;
    bool m_rainbow_quoted_strings;
    std::span<const Rgb> m_rainbow_palette;
    std::span<const Rgb> m_accent_palette;
    const void * m_owner_p;
    std::span<const Rgb> (*m_level_f)(const void *, Level) noexcept;
    std::span<const Rgb> (*m_section_f)(const void *, SectionKind) noexcept;

    std::span<const Rgb> levelPalette(Level level) const noexcept { return m_level_f(m_owner_p, level); }
    std::span<const Rgb> sectionPalette(SectionKind kind) const noexcept { return m_section_f(m_owner_p, kind); }
};

ThemeView make_theme_view(const Theme & theme) noexcept
{
    return ThemeView {
        .m_muted = theme.getMutedColor(),
        .m_text = theme.getTextColor(),
        .m_use_default_text_color = theme.usesDefaultTextColor(),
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

void append_message_ansi_to(
    details::BoundedWriter & out,
    std::string_view text,
    const Record & record,
    SectionColorMode color_mode,
    std::span<const Rgb> section_palette,
    bool bold,
    const ThemeView & theme) noexcept
{
    // Priority: per-call NTTP custom stops > per-call NTTP TextStyle > section color config > Theme default.
    if (not record.m_custom_palette.empty()) {
        details::append_gradient_ansi_to(out, text, record.m_custom_palette, bold);
        return;
    }
    if (record.m_style == TextStyle::eRainbow and not theme.m_rainbow_palette.empty()) {
        details::append_gradient_ansi_to(out, text, theme.m_rainbow_palette, bold);
        return;
    }
    if (record.m_style == TextStyle::eAccent and not theme.m_accent_palette.empty()) {
        details::append_gradient_ansi_to(out, text, theme.m_accent_palette, bold);
        return;
    }

    switch (color_mode) {
        case SectionColorMode::eAuto: {
            const auto theme_msg_palette = theme.sectionPalette(SectionKind::eMessage);
            if (theme_msg_palette.size() > 1) {
                details::append_gradient_ansi_to(out, text, theme_msg_palette, bold);
                return;
            }
            std::optional<Rgb> base_color {};
            if (theme_msg_palette.size() == 1) {
                base_color = theme_msg_palette.front();
            } else if (not theme.m_use_default_text_color) {
                base_color = theme.m_text;
            }
            if (theme.m_rainbow_quoted_strings and not theme.m_rainbow_palette.empty()) {
                append_quoted_rainbow(out, text, theme.m_rainbow_palette, base_color, bold);
            } else {
                append_with_optional_color(out, text, base_color, bold);
            }
            return;
        }
        case SectionColorMode::eTerminalDefault:
            append_bold_plain(out, text, bold);
            return;
        case SectionColorMode::eSolid: {
            const std::optional<Rgb> base_color = section_palette.empty()
                ? std::nullopt
                : std::optional<Rgb> {section_palette.front()};
            if (theme.m_rainbow_quoted_strings and not theme.m_rainbow_palette.empty()) {
                append_quoted_rainbow(out, text, theme.m_rainbow_palette, base_color, bold);
            } else {
                append_with_optional_color(out, text, base_color, bold);
            }
            return;
        }
        case SectionColorMode::eGradient:
            append_palette_or_plain(out, text, section_palette, bold);
            return;
        case SectionColorMode::eLevelPalette:
            append_palette_or_plain(out, text, theme.levelPalette(record.m_level), bold);
            return;
        case SectionColorMode::eRainbow:
            append_palette_or_plain(out, text, theme.m_rainbow_palette, bold);
            return;
        case SectionColorMode::eAccent:
            append_palette_or_plain(out, text, theme.m_accent_palette, bold);
            return;
    }
}

void append_section_ansi_to(
    details::BoundedWriter & out,
    std::string_view text,
    const Record & record,
    SectionKind kind,
    SectionColorMode color_mode,
    std::span<const Rgb> section_palette,
    bool bold,
    const ThemeView & theme) noexcept
{
    if (kind == SectionKind::eMessage) {
        append_message_ansi_to(out, text, record, color_mode, section_palette, bold, theme);
        return;
    }

    switch (color_mode) {
        case SectionColorMode::eAuto: {
            if (kind == SectionKind::eLevel) {
                append_palette_or_plain(out, text, theme.levelPalette(record.m_level), bold);
                return;
            }
            const auto theme_pal = theme.sectionPalette(kind);
            if (not theme_pal.empty()) {
                details::append_gradient_ansi_to(out, text, theme_pal, bold);
            } else {
                details::append_color_ansi_to(out, text, theme.m_muted, bold);
            }
            return;
        }
        case SectionColorMode::eTerminalDefault:
            append_bold_plain(out, text, bold);
            return;
        case SectionColorMode::eSolid:
        case SectionColorMode::eGradient:
            append_palette_or_plain(out, text, section_palette, bold);
            return;
        case SectionColorMode::eLevelPalette:
            append_palette_or_plain(out, text, theme.levelPalette(record.m_level), bold);
            return;
        case SectionColorMode::eRainbow:
            append_palette_or_plain(out, text, theme.m_rainbow_palette, bold);
            return;
        case SectionColorMode::eAccent:
            append_palette_or_plain(out, text, theme.m_accent_palette, bold);
            return;
    }
}

std::string_view finalize_line_buffer(
    std::span<char> full_buf,
    details::BoundedWriter & body_writer,
    bool ansi_mode) noexcept
{
    if (full_buf.empty()) { return {}; }
    if (body_writer.isTruncated()) {
        body_writer.trimToUtf8Boundary();
    }
    std::size_t len = body_writer.size();
    if (ansi_mode and body_writer.isTruncated() and len + 5 <= full_buf.size()) {
        std::memcpy(full_buf.data() + len, "\x1b[0m", 4);
        len += 4;
    }
    if (len < full_buf.size()) {
        full_buf[len++] = '\n';
    } else {
        full_buf[full_buf.size() - 1] = '\n';
        len = full_buf.size();
    }
    return {full_buf.data(), len};
}

} // namespace

namespace details {

std::string_view format_record_plain_into(
    const Record & record,
    const PmrFormatOptions & options,
    std::span<char> line_buf,
    std::span<char> section_buf) noexcept
{
    if (line_buf.empty()) { return {}; }
    const std::size_t body_cap = line_buf.size() > 1 ? line_buf.size() - 1 : 0;
    BoundedWriter out {line_buf.data(), body_cap};
    BoundedWriter scratch {section_buf};

    const std::string_view separator {options.m_separator.data(), options.m_separator.size()};
    bool has_emitted = false;
    bool saw_message = false;

    for (const auto & section : options.m_sections) {
        if (section.m_kind == SectionKind::eMessage) { saw_message = true; }
        if (not section.isEnabled()) { continue; }
        const std::string_view fmt {section.m_format.data(), section.m_format.size()};
        const std::string_view text = render_section_text_into(record, section.m_kind, fmt, scratch);
        if (text.empty()) { continue; }
        if (has_emitted and not separator.empty()) { out.append(separator); }
        out.append(text);
        has_emitted = true;
    }

    if (not saw_message and not record.m_message.empty()) {
        if (has_emitted and not separator.empty()) { out.append(separator); }
        out.append(record.m_message);
    }

    return finalize_line_buffer(line_buf, out, false);
}

std::string_view format_record_ansi_into(
    const Record & record,
    const PmrFormatOptions & options,
    const PmrTheme & theme,
    std::span<char> line_buf,
    std::span<char> section_buf) noexcept
{
    if (line_buf.empty()) { return {}; }
    // Reserve 5 bytes at the end for "\x1b[0m\n" if truncation occurs mid-line.
    const std::size_t body_cap = line_buf.size() > 5 ? line_buf.size() - 5 : 0;
    BoundedWriter out {line_buf.data(), body_cap};
    BoundedWriter scratch {section_buf};
    const ThemeView theme_view = make_theme_view(theme);

    const std::string_view separator {options.m_separator.data(), options.m_separator.size()};
    bool has_emitted = false;
    bool saw_message = false;

    for (const auto & section : options.m_sections) {
        if (section.m_kind == SectionKind::eMessage) { saw_message = true; }
        if (not section.isEnabled()) { continue; }
        const std::string_view fmt {section.m_format.data(), section.m_format.size()};
        const std::string_view text = render_section_text_into(record, section.m_kind, fmt, scratch);
        if (text.empty()) { continue; }
        if (has_emitted and not separator.empty()) { out.append(separator); }
        append_section_ansi_to(
            out, text, record, section.m_kind, section.m_color_mode,
            section.m_palette, section.isBoldFor(record.m_level), theme_view);
        has_emitted = true;
    }

    if (not saw_message and not record.m_message.empty()) {
        if (has_emitted and not separator.empty()) { out.append(separator); }
        append_message_ansi_to(out, record.m_message, record, SectionColorMode::eAuto, {}, false, theme_view);
    }

    return finalize_line_buffer(line_buf, out, true);
}

} // namespace details

std::string format_record_plain(const Record & record, const FormatOptions & options)
{
    const std::size_t line_cap = std::max<std::size_t>(512, record.m_message.size() + 256);
    const std::size_t sec_cap = std::max<std::size_t>(256, record.m_message.size() + 128);
    std::string line_storage(line_cap, '\0');
    std::string sec_storage(sec_cap, '\0');

    details::BoundedWriter out {line_storage.data(), line_storage.size() - 1};
    details::BoundedWriter scratch {sec_storage.data(), sec_storage.size()};
    const std::string_view separator = options.getSeparator();
    bool has_emitted = false;
    bool saw_message = false;

    for (const auto & section : options.getSections()) {
        if (section.getKind() == SectionKind::eMessage) { saw_message = true; }
        if (not section.isEnabled()) { continue; }
        const std::string_view text = render_section_text_into(record, section.getKind(), section.getFormat(), scratch);
        if (text.empty()) { continue; }
        if (has_emitted and not separator.empty()) { out.append(separator); }
        out.append(text);
        has_emitted = true;
    }

    if (not saw_message and not record.m_message.empty()) {
        if (has_emitted and not separator.empty()) { out.append(separator); }
        out.append(record.m_message);
    }

    const std::string_view rendered = finalize_line_buffer(line_storage, out, false);
    line_storage.resize(rendered.size());
    return line_storage;
}

std::string format_record_ansi(const Record & record, const FormatOptions & options, const Theme & theme)
{
    const std::size_t line_cap = std::max<std::size_t>(2048, record.m_message.size() * 24 + 512);
    const std::size_t sec_cap = std::max<std::size_t>(256, record.m_message.size() + 128);
    std::string line_storage(line_cap, '\0');
    std::string sec_storage(sec_cap, '\0');

    details::BoundedWriter out {line_storage.data(), line_storage.size() - 5};
    details::BoundedWriter scratch {sec_storage.data(), sec_storage.size()};
    const ThemeView theme_view = make_theme_view(theme);
    const std::string_view separator = options.getSeparator();
    bool has_emitted = false;
    bool saw_message = false;

    for (const auto & section : options.getSections()) {
        if (section.getKind() == SectionKind::eMessage) { saw_message = true; }
        if (not section.isEnabled()) { continue; }
        const std::string_view text = render_section_text_into(record, section.getKind(), section.getFormat(), scratch);
        if (text.empty()) { continue; }
        if (has_emitted and not separator.empty()) { out.append(separator); }
        append_section_ansi_to(
            out, text, record, section.getKind(), section.getColorMode(),
            section.getPalette(), section.isBoldFor(record.m_level), theme_view);
        has_emitted = true;
    }

    if (not saw_message and not record.m_message.empty()) {
        if (has_emitted and not separator.empty()) { out.append(separator); }
        append_message_ansi_to(out, record.m_message, record, SectionColorMode::eAuto, {}, false, theme_view);
    }

    const std::string_view rendered = finalize_line_buffer(line_storage, out, true);
    line_storage.resize(rendered.size());
    return line_storage;
}

} // namespace lcf::log
