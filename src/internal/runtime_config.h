#pragma once

#include <log/Theme.h>
#include <log/config/defaults.h>
#include <log/declarations/enums.h>
#include <log/declarations/structs.h>
#include <log/options.h>
#include <log/sinks.h>

#include "BoundedWriter.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <expected>
#include <iterator>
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

constexpr StorageRequirements container_overhead(std::size_t count) noexcept
{
#if defined(_ITERATOR_DEBUG_LEVEL) && _ITERATOR_DEBUG_LEVEL != 0
    // MSVC allocates a two-pointer iterator proxy per container, even when empty.
    return StorageRequirements::for_type<void *>(2u * count);
#else
    (void)count;
    return {};
#endif
}

constexpr StorageRequirements storage_for_string(std::size_t length) noexcept
{
    if (length == 0u) { return {}; }
    // Matches MSVC/libc++ 16-byte string capacity rounding (>= libstdc++ length + 1).
    return {(length | std::size_t {15u}) + 1u, alignof(void *)};
}

template <std::size_t N, std::size_t... Is>
std::array<std::pmr::vector<Rgb>, N> make_pmr_palette_array_impl(std::pmr::memory_resource * resource_p, std::index_sequence<Is...>)
{
    return {(static_cast<void>(Is), std::pmr::vector<Rgb> {resource_p})...};
}

template <std::size_t N>
std::array<std::pmr::vector<Rgb>, N> make_pmr_palette_array(std::pmr::memory_resource * resource_p)
{
    return make_pmr_palette_array_impl<N>(resource_p, std::make_index_sequence<N> {});
}

struct PmrSectionOptions
{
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
        SectionOptions out {m_kind, std::string_view {m_format.data(), m_format.size()}};
        out.setEnabled(m_enabled);
        switch (m_color_mode) {
            case SectionColorMode::eSolid: {
                if (not m_palette.empty()) { out.setColor(m_palette.front()); }
                else { out.setColorMode(m_color_mode); }
            } break;
            case SectionColorMode::eGradient: { out.setPalette(std::span<const Rgb> {m_palette}); } break;
            default: { out.setColorMode(m_color_mode); } break;
        }
        if (m_bold.has_value()) { out.setBold(*m_bold); }
        return out;
    }

    SectionKind m_kind = SectionKind::eMessage;
    bool m_enabled = true;
    std::pmr::string m_format;
    SectionColorMode m_color_mode = SectionColorMode::eAuto;
    std::pmr::vector<Rgb> m_palette;
    std::optional<bool> m_bold {};
};

struct PmrFormatOptions
{
    PmrFormatOptions(const FormatOptions & src, std::pmr::memory_resource & resource) :
        m_separator(src.getSeparator().data(), src.getSeparator().size(), &resource),
        m_sections(&resource)
    {
        const auto src_sections = src.getSections();
        const bool has_message = std::ranges::any_of(src_sections, [](const SectionOptions & sec) noexcept {
            return sec.getKind() == SectionKind::eMessage;
        });
        m_sections.reserve(src_sections.size() + static_cast<std::size_t>(not has_message));
        for (const auto & sec : src_sections) { m_sections.emplace_back(sec, &resource); }
        if (not has_message) { m_sections.emplace_back(SectionOptions::message(), &resource); }
    }

    static StorageRequirements storage_requirements(const FormatOptions & src) noexcept
    {
        StorageRequirements req {};
        req += container_overhead(1u);
        req += storage_for_string(src.getSeparator().size());
        req += container_overhead(1u);
        const auto sections = src.getSections();
        const bool has_message = std::ranges::any_of(sections, [](const SectionOptions & sec) noexcept {
            return sec.getKind() == SectionKind::eMessage;
        });
        const std::size_t section_count = sections.size() + static_cast<std::size_t>(not has_message);
        req += StorageRequirements::for_type<PmrSectionOptions>(section_count);
        for (const auto & sec : sections) {
            req += container_overhead(1u);
            req += storage_for_string(sec.getFormat().size());
            req += container_overhead(1u);
            req += StorageRequirements::for_type<Rgb>(sec.getPalette().size());
        }
        if (not has_message) {
            req += container_overhead(1u);
            req += storage_for_string(SectionOptions::default_format_for(SectionKind::eMessage).size());
            req += container_overhead(1u);
        }
        return req;
    }
    FormatOptions toFormatOptions() const
    {
        FormatOptions out;
        out.setSeparator(std::string_view {m_separator.data(), m_separator.size()});
        std::vector<SectionOptions> sections;
        sections.reserve(m_sections.size());
        std::ranges::transform(m_sections, std::back_inserter(sections), &PmrSectionOptions::toSectionOptions);
        out.setSections(std::move(sections));
        return out;
    }

    std::pmr::string m_separator;
    std::pmr::vector<PmrSectionOptions> m_sections;
};

struct PmrTheme
{
    PmrTheme(const Theme & src, std::pmr::memory_resource & resource) :
        m_muted(src.getMutedColor()),
        m_text(src.getTextColor()),
        m_use_default_text_color(src.isUsingDefaultTextColor()),
        m_rainbow_quoted_strings(src.hasRainbowQuotedStrings()),
        m_level_palettes(make_pmr_palette_array<k_loggable_level_count>(&resource)),
        m_section_palettes(make_pmr_palette_array<k_section_kind_count>(&resource)),
        m_rainbow_palette(&resource),
        m_accent_palette(&resource)
    {
        for (auto [index, dst] : std::views::enumerate(m_level_palettes)) {
            const auto pal = src.getLevelPalette(static_cast<Level>(index));
            dst.assign(pal.begin(), pal.end());
        }
        for (auto [index, dst] : std::views::enumerate(m_section_palettes)) {
            const auto pal = src.getSectionPalette(static_cast<SectionKind>(index));
            dst.assign(pal.begin(), pal.end());
        }
        const auto rainbow_pal = src.getRainbowPalette();
        m_rainbow_palette.assign(rainbow_pal.begin(), rainbow_pal.end());
        const auto accent_pal = src.getAccentPalette();
        m_accent_palette.assign(accent_pal.begin(), accent_pal.end());
    }

    static StorageRequirements storage_requirements(const Theme & src) noexcept
    {
        StorageRequirements req {};
        req += container_overhead(k_loggable_level_count + k_section_kind_count + 2u);
        for (const std::size_t i : std::views::iota(std::size_t {0u}, k_loggable_level_count)) {
            req += StorageRequirements::for_type<Rgb>(src.getLevelPalette(static_cast<Level>(i)).size());
        }
        for (const std::size_t i : std::views::iota(std::size_t {0u}, k_section_kind_count)) {
            req += StorageRequirements::for_type<Rgb>(src.getSectionPalette(static_cast<SectionKind>(i)).size());
        }
        req += StorageRequirements::for_type<Rgb>(src.getRainbowPalette().size());
        req += StorageRequirements::for_type<Rgb>(src.getAccentPalette().size());
        return req;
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
        for (const auto [index, pal] : std::views::enumerate(m_level_palettes)) {
            out.setLevelPalette(static_cast<Level>(index), std::span<const Rgb> {pal});
        }
        for (const auto [index, pal] : std::views::enumerate(m_section_palettes)) {
            out.setSectionPalette(static_cast<SectionKind>(index), std::span<const Rgb> {pal});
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

    Rgb m_muted = Theme::k_default_muted_color;
    Rgb m_text = Theme::k_default_text_color;
    bool m_use_default_text_color = true;
    bool m_rainbow_quoted_strings = false;
    std::array<std::pmr::vector<Rgb>, k_loggable_level_count> m_level_palettes;
    std::array<std::pmr::vector<Rgb>, k_section_kind_count> m_section_palettes;
    std::pmr::vector<Rgb> m_rainbow_palette;
    std::pmr::vector<Rgb> m_accent_palette;
};

void append_color_ansi_to(BoundedWriter & out, std::string_view utf8_text, Rgb color, bool bold) noexcept;
void append_gradient_ansi_to(BoundedWriter & out, std::string_view utf8_text, std::span<const Rgb> stops, bool bold = false, double phase_shift = 0.0, bool wrap = false) noexcept;
std::string_view format_record_plain_into(const Record & record, const PmrFormatOptions & options, std::span<char> line_buf, std::span<char> section_buf) noexcept;
std::string_view format_record_ansi_into(const Record & record, const PmrFormatOptions & options, const PmrTheme & theme, std::span<char> line_buf, std::span<char> section_buf) noexcept;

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
    SinkFormatBuffers(const FormatOptions & format, std::size_t max_message_bytes, std::size_t max_line_bytes, std::pmr::memory_resource & resource) :
        m_format(format, resource),
        m_line_buf(effective_line_buffer_bytes(max_line_bytes), '\0', &resource),
        m_section_buf(effective_section_buffer_bytes(max_message_bytes), '\0', &resource) {}

    static StorageRequirements storage_requirements(const FormatOptions & format, std::size_t max_message_bytes, std::size_t max_line_bytes) noexcept
    {
        StorageRequirements req {};
        req += PmrFormatOptions::storage_requirements(format);
        req += container_overhead(1u);
        req += StorageRequirements::for_type<char>(effective_line_buffer_bytes(max_line_bytes));
        req += container_overhead(1u);
        req += StorageRequirements::for_type<char>(effective_section_buffer_bytes(max_message_bytes));
        return req;
    }
    void setFormat(const FormatOptions & format, std::pmr::memory_resource & resource) { m_format = PmrFormatOptions {format, resource}; }
    FormatOptions toFormatOptions() const { return m_format.toFormatOptions(); }
    std::string_view formatPlain(const Record & record) noexcept { return format_record_plain_into(record, m_format, m_line_buf, m_section_buf); }
    std::string_view formatAnsi(const Record & record, const PmrTheme & theme) noexcept { return format_record_ansi_into(record, m_format, theme, m_line_buf, m_section_buf); }

    PmrFormatOptions m_format;
    std::pmr::vector<char> m_line_buf;
    std::pmr::vector<char> m_section_buf;
};

struct SinkAccess
{
    static StorageRequirements console_storage_requirements(const ConsoleSinkOptions & options, std::size_t max_message_bytes, std::size_t max_line_bytes) noexcept;
    static StorageRequirements file_storage_requirements(const FileSinkOptions & options, std::size_t max_message_bytes, std::size_t max_line_bytes) noexcept;
    static ConsoleSink make_console_pmr(const ConsoleSinkOptions & options, std::size_t max_message_bytes, std::size_t max_line_bytes, std::pmr::memory_resource & resource);
    static std::expected<FileSink, std::error_code> make_file_pmr(const FileSinkOptions & options, std::size_t max_message_bytes, std::size_t max_line_bytes, std::pmr::memory_resource & resource) noexcept;
    static CallbackSink make_callback_pmr(std::function<void(const Record &)> callback, std::pmr::memory_resource & resource);
};

} // namespace lcf::log::details
