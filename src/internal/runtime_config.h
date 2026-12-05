#pragma once

#include <log/sinks.h>
#include <log/Theme.h>
#include <log/declarations/enums.h>
#include <log/declarations/structs.h>
#include <log/options.h>

#include "BoundedWriter.h"

#include <array>
#include <atomic>
#include <cstddef>
#include <expected>
#include <memory>
#include <memory_resource>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace lcf::log::details {

inline constexpr std::size_t k_shared_ctrl_overhead = 128;
inline constexpr std::size_t k_pmr_alloc_slack = 64;
inline constexpr std::size_t k_default_sink_message_bytes = 512;
inline constexpr std::size_t k_default_sink_line_bytes = 2048;
inline constexpr std::size_t k_min_line_bytes = 32;
inline constexpr std::size_t k_min_section_message_bytes = 64;
inline constexpr std::size_t k_section_extra_bytes = 256;

constexpr std::size_t effective_line_buffer_bytes(std::size_t max_line_bytes) noexcept
{
    return max_line_bytes < k_min_line_bytes ? k_min_line_bytes : max_line_bytes;
}

constexpr std::size_t effective_section_buffer_bytes(std::size_t max_message_bytes) noexcept
{
    return (max_message_bytes < k_min_section_message_bytes ? k_min_section_message_bytes : max_message_bytes) + k_section_extra_bytes;
}

template <typename T>
constexpr StorageRequirements storage_for_shared() noexcept
{
    return StorageRequirements {sizeof(T) + k_shared_ctrl_overhead, alignof(std::max_align_t)};
}

constexpr StorageRequirements storage_for_string(std::size_t length) noexcept
{
    return length == 0 ? StorageRequirements {} : StorageRequirements {length + k_pmr_alloc_slack, alignof(std::max_align_t)};
}

template <typename T>
constexpr StorageRequirements storage_for_vector(std::size_t count) noexcept
{
    if (count == 0) { return {}; }
    return StorageRequirements::for_type<T>(count) + StorageRequirements {k_pmr_alloc_slack, alignof(std::max_align_t)};
}

struct PmrSectionOptions
{
    SectionKind m_kind = SectionKind::eMessage;
    bool m_enabled = true;
    std::pmr::string m_format;
    SectionColorMode m_color_mode = SectionColorMode::eAuto;
    std::pmr::vector<Rgb> m_palette;
    std::optional<bool> m_bold {};

    PmrSectionOptions(const SectionOptions & src, std::pmr::memory_resource * resource_p) :
        m_kind(src.getKind()),
        m_enabled(src.isEnabled()),
        m_format(src.getFormat().data(), src.getFormat().size(), resource_p),
        m_color_mode(src.getColorMode()),
        m_palette(src.getPalette().begin(), src.getPalette().end(), resource_p),
        m_bold(src.getBoldOverride()) {}

    bool isEnabled() const noexcept { return m_kind == SectionKind::eMessage or m_enabled; }
    bool isBoldFor(Level level) const noexcept
    {
        if (m_bold.has_value()) { return *m_bold; }
        return m_kind == SectionKind::eLevel and level >= Level::eWarn;
    }

    SectionOptions toSectionOptions() const
    {
        SectionOptions out {m_kind, std::string {m_format.data(), m_format.size()}};
        out.setEnabled(m_enabled);
        switch (m_color_mode) {
            case SectionColorMode::eSolid:    { if (not m_palette.empty()) { out.setColor(m_palette.front()); } else { out.setColorMode(m_color_mode); } } break;
            case SectionColorMode::eGradient: { out.setPalette(std::span<const Rgb> {m_palette}); } break;
            default:                          { out.setColorMode(m_color_mode); } break;
        }
        if (m_bold.has_value()) { out.setBold(*m_bold); }
        return out;
    }
};

struct PmrFormatOptions
{
    std::pmr::string m_separator;
    std::pmr::vector<PmrSectionOptions> m_sections;

    explicit PmrFormatOptions(std::pmr::memory_resource * resource_p) : m_separator(resource_p), m_sections(resource_p) {}

    static PmrFormatOptions from_options(const FormatOptions & src, std::pmr::memory_resource & resource)
    {
        PmrFormatOptions out {&resource};
        const auto & sep = src.getSeparator();
        out.m_separator.assign(sep.data(), sep.size());
        const auto src_sections = src.getSections();
        out.m_sections.reserve(src_sections.size() + 1);
        bool has_message = false;
        for (const auto & sec : src_sections) {
            if (sec.getKind() == SectionKind::eMessage) { has_message = true; }
            out.m_sections.emplace_back(sec, &resource);
        }
        if (not has_message) {
            out.m_sections.emplace_back(SectionOptions::message(), &resource);
        }
        return out;
    }

    FormatOptions toFormatOptions() const
    {
        FormatOptions out;
        out.setSeparator(std::string {m_separator.data(), m_separator.size()});
        std::vector<SectionOptions> sections;
        sections.reserve(m_sections.size());
        for (const auto & sec : m_sections) {
            sections.push_back(sec.toSectionOptions());
        }
        out.setSections(std::move(sections));
        return out;
    }

    static StorageRequirements storage_requirements(const FormatOptions & src) noexcept
    {
        StorageRequirements req {};
        req += storage_for_string(src.getSeparator().size());
        const auto sections = src.getSections();
        req += storage_for_vector<PmrSectionOptions>(sections.size() + 1);
        for (const auto & sec : sections) {
            req += storage_for_string(sec.getFormat().size());
            req += storage_for_vector<Rgb>(sec.getPalette().size());
        }
        return req;
    }
};

struct PmrTheme
{
    Rgb m_muted = rgb(0x737A86);
    Rgb m_text = rgb(0xABB2BF);
    bool m_use_default_text_color = true;
    bool m_rainbow_quoted_strings = false;
    std::array<std::pmr::vector<Rgb>, 6> m_level_palettes;
    std::array<std::pmr::vector<Rgb>, k_section_kind_count> m_section_palettes;
    std::pmr::vector<Rgb> m_rainbow_palette;
    std::pmr::vector<Rgb> m_accent_palette;

    explicit PmrTheme(std::pmr::memory_resource * resource_p) :
        m_level_palettes {
            std::pmr::vector<Rgb> {resource_p}, std::pmr::vector<Rgb> {resource_p},
            std::pmr::vector<Rgb> {resource_p}, std::pmr::vector<Rgb> {resource_p},
            std::pmr::vector<Rgb> {resource_p}, std::pmr::vector<Rgb> {resource_p},
        },
        m_section_palettes {
            std::pmr::vector<Rgb> {resource_p}, std::pmr::vector<Rgb> {resource_p},
            std::pmr::vector<Rgb> {resource_p}, std::pmr::vector<Rgb> {resource_p},
            std::pmr::vector<Rgb> {resource_p}, std::pmr::vector<Rgb> {resource_p},
            std::pmr::vector<Rgb> {resource_p},
        },
        m_rainbow_palette(resource_p),
        m_accent_palette(resource_p) {}

    static PmrTheme from_theme(const Theme & src, std::pmr::memory_resource & resource)
    {
        PmrTheme out {&resource};
        out.m_muted = src.getMutedColor();
        out.m_text = src.getTextColor();
        out.m_use_default_text_color = src.usesDefaultTextColor();
        out.m_rainbow_quoted_strings = src.hasRainbowQuotedStrings();
        for (std::size_t i = 0; i < out.m_level_palettes.size(); ++i) {
            const auto pal = src.getLevelPalette(static_cast<Level>(i));
            out.m_level_palettes[i].assign(pal.begin(), pal.end());
        }
        for (std::size_t i = 0; i < out.m_section_palettes.size(); ++i) {
            const auto pal = src.getSectionPalette(static_cast<SectionKind>(i));
            out.m_section_palettes[i].assign(pal.begin(), pal.end());
        }
        const auto rainbow = src.getRainbowPalette();
        out.m_rainbow_palette.assign(rainbow.begin(), rainbow.end());
        const auto accent = src.getAccentPalette();
        out.m_accent_palette.assign(accent.begin(), accent.end());
        return out;
    }

    Theme toTheme() const
    {
        Theme out;
        out.setMutedColor(m_muted)
            .setTextColor(m_text)
            .setUseDefaultTextColor(m_use_default_text_color)
            .setRainbowQuotedStrings(m_rainbow_quoted_strings)
            .setRainbowPalette(std::span<const Rgb> {m_rainbow_palette})
            .setAccentPalette(std::span<const Rgb> {m_accent_palette});
        for (std::size_t i = 0; i < m_level_palettes.size(); ++i) {
            out.setLevelPalette(static_cast<Level>(i), std::span<const Rgb> {m_level_palettes[i]});
        }
        for (std::size_t i = 0; i < m_section_palettes.size(); ++i) {
            out.setSectionPalette(static_cast<SectionKind>(i), std::span<const Rgb> {m_section_palettes[i]});
        }
        return out;
    }

    std::span<const Rgb> getLevelPalette(Level level) const noexcept
    {
        const auto idx = level_index(level);
        return idx < m_level_palettes.size() ? std::span<const Rgb> {m_level_palettes[idx]} : std::span<const Rgb> {};
    }

    std::span<const Rgb> getSectionPalette(SectionKind kind) const noexcept
    {
        const auto idx = section_index(kind);
        return idx < m_section_palettes.size() ? std::span<const Rgb> {m_section_palettes[idx]} : std::span<const Rgb> {};
    }

    static StorageRequirements storage_requirements(const Theme & src) noexcept
    {
        StorageRequirements req {};
        for (std::size_t i = 0; i < 6; ++i) {
            req += storage_for_vector<Rgb>(src.getLevelPalette(static_cast<Level>(i)).size());
        }
        for (std::size_t i = 0; i < k_section_kind_count; ++i) {
            req += storage_for_vector<Rgb>(src.getSectionPalette(static_cast<SectionKind>(i)).size());
        }
        req += storage_for_vector<Rgb>(src.getRainbowPalette().size());
        req += storage_for_vector<Rgb>(src.getAccentPalette().size());
        return req;
    }
};

// Zero-allocation color & record formatting helpers (implemented in ansi_color.cpp & format_record.cpp).
void append_color_ansi_to(BoundedWriter & out, std::string_view utf8_text, Rgb color, bool bold) noexcept;
void append_gradient_ansi_to(BoundedWriter & out, std::string_view utf8_text, std::span<const Rgb> stops, bool bold = false, double phase_shift = 0.0, bool wrap = false) noexcept;
std::string_view format_record_plain_into(const Record & record, const PmrFormatOptions & options, std::span<char> line_buf, std::span<char> section_buf) noexcept;
std::string_view format_record_ansi_into(const Record & record, const PmrFormatOptions & options, const PmrTheme & theme, std::span<char> line_buf, std::span<char> section_buf) noexcept;

// Composable atomic level filter shared by built-in sinks.
class SinkLevelFilter
{
public:
    explicit SinkLevelFilter(Level level = Level::eTrace) noexcept : m_min_level(static_cast<std::uint8_t>(level)) {}
    void setLevel(Level level) noexcept { m_min_level.store(static_cast<std::uint8_t>(level), std::memory_order_relaxed); }
    Level getLevel() const noexcept { return static_cast<Level>(m_min_level.load(std::memory_order_relaxed)); }
    bool shouldLog(Level level) const noexcept
    {
        const Level min_level = this->getLevel();
        return level >= min_level and min_level != Level::eOff;
    }
private:
    std::atomic<std::uint8_t> m_min_level {static_cast<std::uint8_t>(Level::eTrace)};
};

// Composable PMR format options and pre-allocated line/section scratch buffers shared by formatted sinks.
struct SinkFormatBuffers
{
    PmrFormatOptions m_format;
    std::pmr::vector<char> m_line_buf;
    std::pmr::vector<char> m_section_buf;

    SinkFormatBuffers(const FormatOptions & format, std::size_t max_message_bytes, std::size_t max_line_bytes, std::pmr::memory_resource & resource) :
        m_format(PmrFormatOptions::from_options(format, resource)),
        m_line_buf(effective_line_buffer_bytes(max_line_bytes), '\0', &resource),
        m_section_buf(effective_section_buffer_bytes(max_message_bytes), '\0', &resource) {}

    void setFormat(const FormatOptions & format, std::pmr::memory_resource & resource) { m_format = PmrFormatOptions::from_options(format, resource); }
    FormatOptions toFormatOptions() const { return m_format.toFormatOptions(); }
    std::string_view formatPlain(const Record & record) noexcept { return format_record_plain_into(record, m_format, m_line_buf, m_section_buf); }
    std::string_view formatAnsi(const Record & record, const PmrTheme & theme) noexcept { return format_record_ansi_into(record, m_format, theme, m_line_buf, m_section_buf); }

    static StorageRequirements storage_requirements(const FormatOptions & format, std::size_t max_message_bytes, std::size_t max_line_bytes) noexcept
    {
        StorageRequirements req {};
        req += PmrFormatOptions::storage_requirements(format);
        req += storage_for_vector<char>(effective_line_buffer_bytes(max_line_bytes));
        req += storage_for_vector<char>(effective_section_buffer_bytes(max_message_bytes));
        return req;
    }
};

// Internal PMR sink constructors & exact storage-requirement queries (friend of ConsoleSink / FileSink).
struct SinkAccess
{
    static StorageRequirements console_storage_requirements(const ConsoleSinkOptions & options, std::size_t max_message_bytes, std::size_t max_line_bytes) noexcept;
    static StorageRequirements file_storage_requirements(const FileSinkOptions & options, std::size_t max_message_bytes, std::size_t max_line_bytes) noexcept;
    static ConsoleSink make_console_pmr(ConsoleSinkOptions options, std::size_t max_message_bytes, std::size_t max_line_bytes, std::pmr::memory_resource & resource);
    static std::expected<FileSink, std::error_code> try_make_file_pmr(FileSinkOptions options, std::size_t max_message_bytes, std::size_t max_line_bytes, std::pmr::memory_resource & resource);
};

} // namespace lcf::log::details
