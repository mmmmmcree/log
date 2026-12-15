#pragma once

#include <log/Theme.h>
#include <log/config/defaults.h>
#include <log/declarations/enums.h>
#include <log/declarations/structs.h>
#include <log/options.h>
#include <log/sinks.h>
#include <log/utils/storage.h>

#include "BoundedWriter.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <concepts>
#include <cstddef>
#include <expected>
#include <iterator>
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

using lcf::log::storage_requirements_of;

inline constexpr std::size_t k_min_line_bytes = 32u;
inline constexpr std::size_t k_min_section_message_bytes = 64u;
inline constexpr std::size_t k_section_extra_bytes = 256u;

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
    PmrSectionOptions(const SectionOptions & section_options, std::pmr::memory_resource & resource) :
        m_kind(section_options.getKind()),
        m_enabled(section_options.isEnabled()),
        m_format(section_options.getFormat(), std::addressof(resource)),
        m_color_mode(section_options.getColorMode()),
        m_palette(std::from_range, section_options.getPalette(), std::addressof(resource)),
        m_bold_override(section_options.getBoldOverride()) {}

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
        if (not has_message) { m_sections.emplace_back(SectionOptions::message(), resource); }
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
};

template <typename Target>
requires std::same_as<Target, PmrFormatOptions>
StorageRequirements storage_requirements_of(const FormatOptions & format_options) noexcept
{
    StorageRequirements requirements = container_overhead(1u)
        + storage_for_string(format_options.getSeparator().size())
        + container_overhead(1u);
    const std::span<const SectionOptions> sections = format_options.getSections();
    const bool has_message = std::ranges::any_of(sections, [](const SectionOptions & section_options) noexcept {
        return section_options.getKind() == SectionKind::eMessage;
    });
    const std::size_t section_count = sections.size() + static_cast<std::size_t>(not has_message);
    requirements += storage_requirements_of<PmrSectionOptions>(section_count);
    for (const SectionOptions & section_options : sections) {
        requirements += container_overhead(1u)
            + storage_for_string(section_options.getFormat().size())
            + container_overhead(1u)
            + storage_requirements_of<Rgb>(section_options.getPalette().size());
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
        m_use_default_text_color(theme.isUsingDefaultTextColor()),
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

    Theme toTheme() const
    {
        Theme theme;
        theme.setMutedColor(m_muted_color)
            .setTextColor(m_text_color)
            .setUseDefaultTextColor(m_use_default_text_color)
            .setRainbowQuotedStrings(m_rainbow_quoted_strings)
            .setRainbowPalette(std::span<const Rgb> {m_rainbow_palette})
            .setAccentPalette(std::span<const Rgb> {m_accent_palette});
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
    Rgb m_text_color = Theme::k_default_text_color;
    bool m_use_default_text_color = true;
    bool m_rainbow_quoted_strings = false;
    std::array<std::pmr::vector<Rgb>, k_loggable_level_count> m_level_palettes;
    std::array<std::pmr::vector<Rgb>, k_section_kind_count> m_section_palettes;
    std::pmr::vector<Rgb> m_rainbow_palette;
    std::pmr::vector<Rgb> m_accent_palette;
};

template <typename Target>
requires std::same_as<Target, PmrTheme>
StorageRequirements storage_requirements_of(const Theme & theme) noexcept
{
    StorageRequirements requirements = container_overhead(k_loggable_level_count + k_section_kind_count + 2u);
    for (const std::size_t index : std::views::iota(std::size_t {0u}, k_loggable_level_count)) {
        requirements += storage_requirements_of<Rgb>(theme.getLevelPalette(static_cast<Level>(index)).size());
    }
    for (const std::size_t index : std::views::iota(std::size_t {0u}, k_section_kind_count)) {
        requirements += storage_requirements_of<Rgb>(theme.getSectionPalette(static_cast<SectionKind>(index)).size());
    }
    requirements += storage_requirements_of<Rgb>(theme.getRainbowPalette().size())
        + storage_requirements_of<Rgb>(theme.getAccentPalette().size());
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
        return level >= min_level and min_level != Level::eOff;
    }
private:
    std::atomic<std::uint8_t> m_min_level {std::to_underlying(config::k_default_sink_level)};
};

struct SinkFormatBuffers
{
    SinkFormatBuffers(const FormatOptions & format_options, std::size_t max_message_bytes, std::size_t max_line_bytes, std::pmr::memory_resource & resource) :
        m_format_options(format_options, resource),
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

template <typename Target>
requires std::same_as<Target, SinkFormatBuffers>
StorageRequirements storage_requirements_of(const FormatOptions & format_options, std::size_t max_message_bytes, std::size_t max_line_bytes) noexcept
{
    return storage_requirements_of<PmrFormatOptions>(format_options)
        + container_overhead(1u)
        + storage_requirements_of<char>(effective_line_buffer_bytes(max_line_bytes))
        + container_overhead(1u)
        + storage_requirements_of<char>(effective_section_buffer_bytes(max_message_bytes));
}

template <typename Target>
requires std::same_as<Target, ConsoleSinkImpl>
StorageRequirements storage_requirements_of(const ConsoleSinkOptions & console_options, std::size_t max_message_bytes, std::size_t max_line_bytes) noexcept;

template <typename Target>
requires std::same_as<Target, FileSinkImpl>
StorageRequirements storage_requirements_of(const FileSinkOptions & file_options, std::size_t max_message_bytes, std::size_t max_line_bytes) noexcept;

template <>
StorageRequirements storage_requirements_of<ConsoleSinkImpl>(const ConsoleSinkOptions & console_options, std::size_t max_message_bytes, std::size_t max_line_bytes) noexcept;

template <>
StorageRequirements storage_requirements_of<FileSinkImpl>(const FileSinkOptions & file_options, std::size_t max_message_bytes, std::size_t max_line_bytes) noexcept;

struct SinkAccess
{
    static ConsoleSink makeConsolePmr(const ConsoleSinkOptions & console_options, std::size_t max_message_bytes, std::size_t max_line_bytes, std::pmr::memory_resource & resource);
    static std::expected<FileSink, std::error_code> makeFilePmr(const FileSinkOptions & file_options, std::size_t max_message_bytes, std::size_t max_line_bytes, std::pmr::memory_resource & resource) noexcept;
    static CallbackSink makeCallbackPmr(std::function<void(const Record &)> callback, std::pmr::memory_resource & resource);
};

} // namespace lcf::log::details
