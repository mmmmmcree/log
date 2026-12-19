#pragma once

#include <log/config/macros.h>
#include <log/declarations/enums.h>
#include <log/declarations/structs.h>

#include <array>
#include <cstddef>
#include <optional>
#include <span>
#include <utility>

LCF_LOG_EXPORT
namespace lcf::log {

namespace details {

inline constexpr std::array<Rgb, 1> k_default_trace_palette {rgb(0x80848E)};
inline constexpr std::array<Rgb, 2> k_default_debug_palette {rgb(0x56B6C2), rgb(0x61AFEF)};
inline constexpr std::array<Rgb, 2> k_default_info_palette {rgb(0x61AFEF), rgb(0x72E3B2)};
inline constexpr std::array<Rgb, 2> k_default_warn_palette {rgb(0xE5C07B), rgb(0xD19A66)};
inline constexpr std::array<Rgb, 1> k_default_error_palette {rgb(0xE06C75)};
inline constexpr std::array<Rgb, 2> k_default_critical_palette {rgb(0xFF5572), rgb(0xFF88A8)};
inline constexpr std::array<Rgb, 1> k_default_timestamp_palette {rgb(0x52827A)};
inline constexpr std::array<Rgb, 1> k_default_thread_id_palette {rgb(0x8892BF)};
inline constexpr std::array<Rgb, 1> k_default_logger_name_palette {rgb(0x56B6C2)};
inline constexpr std::array<Rgb, 1> k_default_source_location_palette {rgb(0x8A78A8)};
inline constexpr std::array<Rgb, 1> k_default_literal_palette {rgb(0x5C6370)};

inline constexpr std::array<std::span<const Rgb>, k_loggable_level_count> k_default_level_palettes {
    k_default_trace_palette,
    k_default_debug_palette,
    k_default_info_palette,
    k_default_warn_palette,
    k_default_error_palette,
    k_default_critical_palette,
};

inline constexpr std::array<std::span<const Rgb>, k_section_kind_count> k_default_section_palettes {
    k_default_timestamp_palette,
    k_default_thread_id_palette,
    k_default_logger_name_palette,
    {}, // eLevel uses level palettes
    {}, // eMessage uses terminal default unless overridden
    k_default_source_location_palette,
    k_default_literal_palette,
};

inline constexpr std::array<Rgb, 7> k_default_rainbow_palette {
    rgb(0xFF6B8B), rgb(0xFFA95E), rgb(0xFFE066), rgb(0x7BE495), rgb(0x56CFE1), rgb(0x8E94F2), rgb(0xE07BE0),
};

inline constexpr std::array<Rgb, 2> k_default_accent_palette {rgb(0x61AFEF), rgb(0xC678DD)};

} // namespace details

class Theme
{
    using Self = Theme;
public:
    static constexpr Rgb k_default_muted_color = rgb(0x737A86);
public:
    ~Theme() noexcept = default;
    Theme() = default;
    Theme(const Theme &) = default;
    Theme(Theme &&) noexcept = default;
    Theme & operator=(const Theme &) = default;
    Theme & operator=(Theme &&) noexcept = default;
public:
    Self & setMutedColor(Rgb color) noexcept { m_muted_color = color; return *this; }
    Self & setTextColor(Rgb color) noexcept { m_text_color = color; return *this; }
    Self & clearTextColor() noexcept { m_text_color.reset(); return *this; }
    Self & setRainbowQuotedStrings(bool enable) noexcept { m_rainbow_quoted_strings = enable; return *this; }
    Self & setLevelPalette(Level level, std::span<const Rgb> palette_stops)
    {
        if (const std::size_t index = level_index(level); index < m_level_palettes.size()) { m_level_palettes[index].assign_range(palette_stops); }
        return *this;
    }
    Self & setLevelPalette(Level level, Palette palette)
    {
        if (const std::size_t index = level_index(level); index < m_level_palettes.size()) { m_level_palettes[index] = std::move(palette); }
        return *this;
    }
    Self & setRainbowPalette(std::span<const Rgb> palette_stops)
    {
        m_rainbow_palette.assign_range(palette_stops);
        return *this;
    }
    Self & setRainbowPalette(Palette palette) { m_rainbow_palette = std::move(palette); return *this; }
    Self & setAccentPalette(std::span<const Rgb> palette_stops)
    {
        m_accent_palette.assign_range(palette_stops);
        return *this;
    }
    Self & setAccentPalette(Palette palette) { m_accent_palette = std::move(palette); return *this; }
    Self & setSectionColor(SectionKind kind, Rgb color)
    {
        if (const std::size_t index = section_index(kind); index < m_section_palettes.size()) { m_section_palettes[index] = Palette {color}; }
        return *this;
    }
    Self & setSectionPalette(SectionKind kind, std::span<const Rgb> palette_stops)
    {
        if (const std::size_t index = section_index(kind); index < m_section_palettes.size()) { m_section_palettes[index].assign_range(palette_stops); }
        return *this;
    }
    Self & setSectionPalette(SectionKind kind, Palette palette)
    {
        if (const std::size_t index = section_index(kind); index < m_section_palettes.size()) { m_section_palettes[index] = std::move(palette); }
        return *this;
    }
    Self & clearSectionPalette(SectionKind kind) noexcept
    {
        if (const std::size_t index = section_index(kind); index < m_section_palettes.size()) { m_section_palettes[index].clear(); }
        return *this;
    }
public:
    Rgb getMutedColor() const noexcept { return m_muted_color; }
    std::optional<Rgb> getTextColor() const noexcept { return m_text_color; }
    bool hasRainbowQuotedStrings() const noexcept { return m_rainbow_quoted_strings; }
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
    std::span<const Rgb> getRainbowPalette() const noexcept { return m_rainbow_palette; }
    std::span<const Rgb> getAccentPalette() const noexcept { return m_accent_palette; }
public:
    static Theme make_default()
    {
        Theme theme;
        theme.setMutedColor(k_default_muted_color);
        for (std::size_t index = 0u; index < details::k_default_level_palettes.size(); ++index) {
            if (not details::k_default_level_palettes[index].empty()) {
                theme.setLevelPalette(static_cast<Level>(index), details::k_default_level_palettes[index]);
            }
        }
        for (std::size_t index = 0u; index < details::k_default_section_palettes.size(); ++index) {
            if (not details::k_default_section_palettes[index].empty()) {
                theme.setSectionPalette(static_cast<SectionKind>(index), details::k_default_section_palettes[index]);
            }
        }
        theme.setRainbowPalette(details::k_default_rainbow_palette)
            .setAccentPalette(details::k_default_accent_palette);
        return theme;
    }
private:
    Rgb m_muted_color = k_default_muted_color;
    std::optional<Rgb> m_text_color {};
    bool m_rainbow_quoted_strings = false;
    std::array<Palette, k_loggable_level_count> m_level_palettes {};
    std::array<Palette, k_section_kind_count> m_section_palettes {};
    Palette m_rainbow_palette {};
    Palette m_accent_palette {};
};

} // namespace lcf::log
