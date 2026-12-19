#pragma once

#include <log/Theme.h>
#include <log/config/defaults.h>
#include <log/declarations/enums.h>
#include <log/declarations/structs.h>
#include <log/options.h>
#include <log/sinks.h>
#include <log/utils/handle.h>
#include <log/utils/storage.h>

#include "BoundedWriter.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <expected>
#include <iterator>
#include <limits>
#include <memory>
#include <memory_resource>
#include <optional>
#include <ranges>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace lcf::log::details {

using utils::details::container_overhead;

inline constexpr std::size_t k_min_line_bytes = 32u;
inline constexpr std::size_t k_min_section_message_bytes = 64u;
inline constexpr std::size_t k_section_extra_bytes = 256u;

inline constexpr std::array<SectionKind, 6> k_default_section_kinds {
    SectionKind::eTimestamp,
    SectionKind::eThreadId,
    SectionKind::eLoggerName,
    SectionKind::eLevel,
    SectionKind::eMessage,
    SectionKind::eSourceLocation,
};

constexpr std::size_t saturating_mul(std::size_t lhs, std::size_t rhs) noexcept
{
    if (lhs == 0u or rhs == 0u) { return 0u; }
    constexpr std::size_t k_max_size = std::numeric_limits<std::size_t>::max();
    if (lhs > k_max_size / rhs) { return k_max_size; }
    return lhs * rhs;
}

constexpr std::size_t effective_line_buffer_bytes(std::size_t max_line_bytes) noexcept
{
    return std::max(max_line_bytes, k_min_line_bytes);
}

constexpr std::size_t effective_section_buffer_bytes(std::size_t max_message_bytes) noexcept
{
    return std::max(max_message_bytes, k_min_section_message_bytes) + k_section_extra_bytes;
}

constexpr StorageRequirements storage_for_string(std::size_t string_length) noexcept
{
    if (string_length == 0u) { return {}; }
    // Matches MSVC/libc++ 16-byte string capacity rounding (>= libstdc++ length + 1).
    return {(string_length | std::size_t {15u}) + 1u, alignof(void *)};
}

template <std::size_t N>
std::array<std::pmr::vector<Rgb>, N> make_pmr_palette_array(std::pmr::memory_resource & resource)
{
    return [&resource]<std::size_t... Is>(std::index_sequence<Is...>) {
        return std::array<std::pmr::vector<Rgb>, N> {(static_cast<void>(Is), std::pmr::vector<Rgb> {std::addressof(resource)})...};
    }(std::make_index_sequence<N> {});
}

struct PmrSectionOptions
{
    PmrSectionOptions(SectionKind kind, bool enabled, std::string_view format, SectionColorMode color_mode, std::span<const Rgb> palette, std::optional<bool> bold_override, std::pmr::memory_resource & resource) :
        m_kind(kind),
        m_enabled(enabled),
        m_format(format, std::addressof(resource)),
        m_color_mode(color_mode),
        m_palette(std::from_range, palette, std::addressof(resource)),
        m_bold_override(bold_override) {}

    PmrSectionOptions(const SectionOptions & section_options, std::pmr::memory_resource & resource) :
        PmrSectionOptions(
            section_options.getKind(),
            section_options.isEnabled(),
            section_options.getFormat(),
            section_options.getColorMode(),
            section_options.getPalette(),
            section_options.getBoldOverride(),
            resource) {}

    bool isEnabled() const noexcept { return m_kind == SectionKind::eMessage or m_enabled; }
    bool isBoldFor(Level level) const noexcept
    {
        if (m_bold_override.has_value()) { return *m_bold_override; }
        return m_kind == SectionKind::eLevel and level >= Level::eWarn;
    }
    SectionOptions toSectionOptions() const
    {
        SectionOptions section_options {m_kind, std::string_view {m_format}};
        section_options.setEnabled(m_enabled);
        switch (m_color_mode) {
            case SectionColorMode::eSolid: {
                if (not m_palette.empty()) { section_options.setColor(m_palette.front()); }
                else { section_options.setColorMode(m_color_mode); }
            } break;
            case SectionColorMode::eGradient: { section_options.setPalette(std::span<const Rgb> {m_palette}); } break;
            default: { section_options.setColorMode(m_color_mode); } break;
        }
        if (m_bold_override.has_value()) { section_options.setBold(*m_bold_override); }
        return section_options;
    }

    SectionKind m_kind = SectionKind::eMessage;
    bool m_enabled = true;
    std::pmr::string m_format;
    SectionColorMode m_color_mode = SectionColorMode::eAuto;
    std::pmr::vector<Rgb> m_palette;
    std::optional<bool> m_bold_override {};
};

struct PmrFormatOptions
{
    PmrFormatOptions(const FormatOptions & format_options, std::pmr::memory_resource & resource) :
        m_separator(format_options.getSeparator(), std::addressof(resource)),
        m_sections(std::addressof(resource))
    {
        const std::span<const SectionOptions> source_sections = format_options.getSections();
        const bool has_message = std::ranges::any_of(source_sections, [](const SectionOptions & section_options) noexcept {
            return section_options.getKind() == SectionKind::eMessage;
        });
        m_sections.reserve(source_sections.size() + static_cast<std::size_t>(not has_message));
        for (const SectionOptions & section_options : source_sections) { m_sections.emplace_back(section_options, resource); }
        if (not has_message) {
            m_sections.emplace_back(
                SectionKind::eMessage, true, SectionOptions::default_format_for(SectionKind::eMessage),
                SectionColorMode::eAuto, std::span<const Rgb> {}, std::nullopt, resource);
        }
    }

    static PmrFormatOptions make_default(bool enable_source_location, std::pmr::memory_resource & resource)
    {
        PmrFormatOptions result {config::k_default_separator, k_default_section_kinds.size(), resource};
        for (const SectionKind kind : k_default_section_kinds) {
            const bool enabled = (kind != SectionKind::eThreadId) and (enable_source_location or kind != SectionKind::eSourceLocation);
            result.m_sections.emplace_back(
                kind, enabled, SectionOptions::default_format_for(kind),
                SectionColorMode::eAuto, std::span<const Rgb> {}, std::nullopt, resource);
        }
        return result;
    }

    static PmrFormatOptions from_optional(const FormatOptions * format_options_p, bool enable_source_location, std::pmr::memory_resource & resource)
    {
        if (format_options_p != nullptr) { return PmrFormatOptions {*format_options_p, resource}; }
        return make_default(enable_source_location, resource);
    }

    FormatOptions toFormatOptions() const
    {
        FormatOptions format_options;
        format_options.setSeparator(m_separator);
        std::vector<SectionOptions> sections;
        sections.reserve(m_sections.size());
        std::ranges::transform(m_sections, std::back_inserter(sections), &PmrSectionOptions::toSectionOptions);
        format_options.setSections(std::move(sections));
        return format_options;
    }

    std::pmr::string m_separator;
    std::pmr::vector<PmrSectionOptions> m_sections;
private:
    PmrFormatOptions(std::string_view separator, std::size_t section_capacity, std::pmr::memory_resource & resource) :
        m_separator(separator, std::addressof(resource)),
        m_sections(std::addressof(resource))
    {
        m_sections.reserve(section_capacity);
    }
};

constexpr StorageRequirements pmr_default_format_storage_requirements() noexcept
{
    StorageRequirements requirements = container_overhead(1u)
        + storage_for_string(config::k_default_separator.size())
        + container_overhead(1u)
        + utils::storage_requirements_of<PmrSectionOptions>(k_default_section_kinds.size());
    for (const SectionKind kind : k_default_section_kinds) {
        requirements += container_overhead(1u)
            + storage_for_string(SectionOptions::default_format_for(kind).size())
            + container_overhead(1u);
    }
    return requirements;
}

inline StorageRequirements pmr_format_options_storage_requirements(const FormatOptions * format_options_p) noexcept
{
    if (format_options_p == nullptr) { return pmr_default_format_storage_requirements(); }
    StorageRequirements requirements = container_overhead(1u)
        + storage_for_string(format_options_p->getSeparator().size())
        + container_overhead(1u);
    const std::span<const SectionOptions> sections = format_options_p->getSections();
    const bool has_message = std::ranges::any_of(sections, [](const SectionOptions & section_options) noexcept {
        return section_options.getKind() == SectionKind::eMessage;
    });
    const std::size_t section_count = sections.size() + static_cast<std::size_t>(not has_message);
    requirements += utils::storage_requirements_of<PmrSectionOptions>(section_count);
    for (const SectionOptions & section_options : sections) {
        requirements += container_overhead(1u)
            + storage_for_string(section_options.getFormat().size())
            + container_overhead(1u)
            + utils::storage_requirements_of<Rgb>(section_options.getPalette().size());
    }
    if (not has_message) {
        requirements += container_overhead(1u)
            + storage_for_string(SectionOptions::default_format_for(SectionKind::eMessage).size())
            + container_overhead(1u);
    }
    return requirements;
}

struct PmrTheme
{
    PmrTheme(const Theme & theme, std::pmr::memory_resource & resource) :
        m_muted_color(theme.getMutedColor()),
        m_text_color(theme.getTextColor()),
        m_rainbow_quoted_strings(theme.hasRainbowQuotedStrings()),
        m_level_palettes(make_pmr_palette_array<k_loggable_level_count>(resource)),
        m_section_palettes(make_pmr_palette_array<k_section_kind_count>(resource)),
        m_rainbow_palette(std::addressof(resource)),
        m_accent_palette(std::addressof(resource))
    {
        for (const std::size_t index : std::views::iota(std::size_t {0u}, m_level_palettes.size())) {
            m_level_palettes[index].assign_range(theme.getLevelPalette(static_cast<Level>(index)));
        }
        for (const std::size_t index : std::views::iota(std::size_t {0u}, m_section_palettes.size())) {
            m_section_palettes[index].assign_range(theme.getSectionPalette(static_cast<SectionKind>(index)));
        }
        m_rainbow_palette.assign_range(theme.getRainbowPalette());
        m_accent_palette.assign_range(theme.getAccentPalette());
    }

    static PmrTheme make_default(std::pmr::memory_resource & resource)
    {
        PmrTheme theme {resource};
        theme.m_muted_color = Theme::k_default_muted_color;
        for (const std::size_t index : std::views::iota(std::size_t {0u}, k_default_level_palettes.size())) {
            if (not k_default_level_palettes[index].empty()) {
                theme.m_level_palettes[index].assign_range(k_default_level_palettes[index]);
            }
        }
        for (const std::size_t index : std::views::iota(std::size_t {0u}, k_default_section_palettes.size())) {
            if (not k_default_section_palettes[index].empty()) {
                theme.m_section_palettes[index].assign_range(k_default_section_palettes[index]);
            }
        }
        theme.m_rainbow_palette.assign_range(k_default_rainbow_palette);
        theme.m_accent_palette.assign_range(k_default_accent_palette);
        return theme;
    }

    static PmrTheme from_optional(const Theme * theme_p, std::pmr::memory_resource & resource)
    {
        if (theme_p != nullptr) { return PmrTheme {*theme_p, resource}; }
        return make_default(resource);
    }

    Theme toTheme() const
    {
        Theme theme;
        theme.setMutedColor(m_muted_color)
            .setRainbowQuotedStrings(m_rainbow_quoted_strings)
            .setRainbowPalette(std::span<const Rgb> {m_rainbow_palette})
            .setAccentPalette(std::span<const Rgb> {m_accent_palette});
        if (m_text_color.has_value()) { theme.setTextColor(*m_text_color); }
        else { theme.clearTextColor(); }
        for (const std::size_t index : std::views::iota(std::size_t {0u}, m_level_palettes.size())) {
            theme.setLevelPalette(static_cast<Level>(index), std::span<const Rgb> {m_level_palettes[index]});
        }
        for (const std::size_t index : std::views::iota(std::size_t {0u}, m_section_palettes.size())) {
            theme.setSectionPalette(static_cast<SectionKind>(index), std::span<const Rgb> {m_section_palettes[index]});
        }
        return theme;
    }
    std::span<const Rgb> getLevelPalette(Level level) const noexcept
    {
        if (const std::size_t index = level_index(level); index < m_level_palettes.size()) { return m_level_palettes[index]; }
        return {};
    }
    std::span<const Rgb> getSectionPalette(SectionKind kind) const noexcept
    {
        if (const std::size_t index = section_index(kind); index < m_section_palettes.size()) { return m_section_palettes[index]; }
        return {};
    }

    Rgb m_muted_color = Theme::k_default_muted_color;
    std::optional<Rgb> m_text_color {};
    bool m_rainbow_quoted_strings = false;
    std::array<std::pmr::vector<Rgb>, k_loggable_level_count> m_level_palettes;
    std::array<std::pmr::vector<Rgb>, k_section_kind_count> m_section_palettes;
    std::pmr::vector<Rgb> m_rainbow_palette;
    std::pmr::vector<Rgb> m_accent_palette;
private:
    explicit PmrTheme(std::pmr::memory_resource & resource) :
        m_level_palettes(make_pmr_palette_array<k_loggable_level_count>(resource)),
        m_section_palettes(make_pmr_palette_array<k_section_kind_count>(resource)),
        m_rainbow_palette(std::addressof(resource)),
        m_accent_palette(std::addressof(resource)) {}
};

constexpr StorageRequirements pmr_default_theme_storage_requirements() noexcept
{
    StorageRequirements requirements = container_overhead(k_loggable_level_count + k_section_kind_count + 2u);
    for (const std::span<const Rgb> palette : k_default_level_palettes) { requirements += utils::storage_requirements_of<Rgb>(palette.size()); }
    for (const std::span<const Rgb> palette : k_default_section_palettes) { requirements += utils::storage_requirements_of<Rgb>(palette.size()); }
    requirements += utils::storage_requirements_of<Rgb>(k_default_rainbow_palette.size())
        + utils::storage_requirements_of<Rgb>(k_default_accent_palette.size());
    return requirements;
}

inline StorageRequirements pmr_theme_storage_requirements(const Theme * theme_p) noexcept
{
    if (theme_p == nullptr) { return pmr_default_theme_storage_requirements(); }
    StorageRequirements requirements = container_overhead(k_loggable_level_count + k_section_kind_count + 2u);
    for (const std::size_t index : std::views::iota(std::size_t {0u}, k_loggable_level_count)) {
        requirements += utils::storage_requirements_of<Rgb>(theme_p->getLevelPalette(static_cast<Level>(index)).size());
    }
    for (const std::size_t index : std::views::iota(std::size_t {0u}, k_section_kind_count)) {
        requirements += utils::storage_requirements_of<Rgb>(theme_p->getSectionPalette(static_cast<SectionKind>(index)).size());
    }
    requirements += utils::storage_requirements_of<Rgb>(theme_p->getRainbowPalette().size())
        + utils::storage_requirements_of<Rgb>(theme_p->getAccentPalette().size());
    return requirements;
}

void append_color_ansi_to(BoundedWriter & writer, std::string_view utf8_text, Rgb color, bool bold) noexcept;
void append_gradient_ansi_to(BoundedWriter & writer, std::string_view utf8_text, std::span<const Rgb> palette_stops, bool bold = false, double phase_shift = 0.0, bool wrap = false) noexcept;
std::string_view format_record_plain_into(const Record & record, const PmrFormatOptions & format_options, std::span<char> line_buffer, std::span<char> section_buffer) noexcept;
std::string_view format_record_ansi_into(const Record & record, const PmrFormatOptions & format_options, const PmrTheme & theme, std::span<char> line_buffer, std::span<char> section_buffer) noexcept;

class SinkLevelFilter
{
public:
    explicit SinkLevelFilter(Level level = config::k_default_sink_level) noexcept : m_min_level(std::to_underlying(level)) {}
    void setLevel(Level level) noexcept { m_min_level.store(std::to_underlying(level), std::memory_order_relaxed); }
    Level getLevel() const noexcept { return static_cast<Level>(m_min_level.load(std::memory_order_relaxed)); }
    bool shouldLog(Level level) const noexcept
    {
        const Level min_level = this->getLevel();
        return level < Level::eOff and level >= min_level and min_level != Level::eOff;
    }
private:
    std::atomic<std::uint8_t> m_min_level {std::to_underlying(config::k_default_sink_level)};
};

struct SinkFormatBuffers
{
    SinkFormatBuffers(const FormatOptions * format_options_p, bool enable_source_location, std::size_t max_message_bytes, std::size_t max_line_bytes, std::pmr::memory_resource & resource) :
        m_format_options(PmrFormatOptions::from_optional(format_options_p, enable_source_location, resource)),
        m_line_buffer(effective_line_buffer_bytes(max_line_bytes), '\0', std::addressof(resource)),
        m_section_buffer(effective_section_buffer_bytes(max_message_bytes), '\0', std::addressof(resource)) {}

    void setFormat(const FormatOptions & format_options, std::pmr::memory_resource & resource) { m_format_options = PmrFormatOptions {format_options, resource}; }
    FormatOptions toFormatOptions() const { return m_format_options.toFormatOptions(); }
    std::string_view formatPlain(const Record & record) noexcept { return format_record_plain_into(record, m_format_options, m_line_buffer, m_section_buffer); }
    std::string_view formatAnsi(const Record & record, const PmrTheme & theme) noexcept { return format_record_ansi_into(record, m_format_options, theme, m_line_buffer, m_section_buffer); }

    PmrFormatOptions m_format_options;
    std::pmr::vector<char> m_line_buffer;
    std::pmr::vector<char> m_section_buffer;
};

inline StorageRequirements sink_format_buffers_storage_requirements(const FormatOptions * format_options_p, std::size_t max_message_bytes, std::size_t max_line_bytes) noexcept
{
    return pmr_format_options_storage_requirements(format_options_p)
        + container_overhead(1u)
        + utils::storage_requirements_of<char>(effective_line_buffer_bytes(max_line_bytes))
        + container_overhead(1u)
        + utils::storage_requirements_of<char>(effective_section_buffer_bytes(max_message_bytes));
}

StorageRequirements console_sink_impl_storage_requirements(
    const ConsoleSinkOptions & console_options,
    const Theme * fallback_theme_p,
    const FormatOptions * fallback_format_p,
    std::size_t max_message_bytes,
    std::size_t max_line_bytes) noexcept;

StorageRequirements file_sink_impl_storage_requirements(
    const FileSinkOptions & file_options,
    const FormatOptions * fallback_format_p,
    std::size_t max_message_bytes,
    std::size_t max_line_bytes) noexcept;

std::expected<utils::SharedHandle<ConsoleSinkImpl *>, std::error_code> make_console_sink_impl(
    const ConsoleSinkOptions & console_options,
    const Theme * fallback_theme_p,
    const FormatOptions * fallback_format_p,
    std::size_t max_message_bytes,
    std::size_t max_line_bytes,
    std::pmr::memory_resource & resource) noexcept;

std::expected<utils::SharedHandle<FileSinkImpl *>, std::error_code> make_file_sink_impl(
    const FileSinkOptions & file_options,
    const FormatOptions * fallback_format_p,
    std::optional<Level> fallback_flush_level,
    std::size_t max_message_bytes,
    std::size_t max_line_bytes,
    std::pmr::memory_resource & resource) noexcept;

} // namespace lcf::log::details
