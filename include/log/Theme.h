#pragma once

#include <log/config/macros.h>
#include <log/declarations/enums.h>
#include <log/declarations/structs.h>

#include <array>
#include <span>
#include <utility>

LCF_LOG_EXPORT
namespace lcf::log {

class Theme
{
    using Self = Theme;
public:
    static constexpr Rgb k_default_muted_color = rgb(0x737A86);
    static constexpr Rgb k_default_text_color = rgb(0xABB2BF);
public:
    ~Theme() noexcept = default;
    Theme() = default;
    Theme(const Theme &) = default;
    Theme(Theme &&) noexcept = default;
    Theme & operator=(const Theme &) = default;
    Theme & operator=(Theme &&) noexcept = default;
public:
    Self & setMutedColor(Rgb color) noexcept { m_muted_color = color; return *this; }
    Self & setTextColor(Rgb color) noexcept
    {
        m_text_color = color;
        m_use_default_text_color = false;
        return *this;
    }
    Self & setUseDefaultTextColor(bool enable) noexcept { m_use_default_text_color = enable; return *this; }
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
    Rgb getTextColor() const noexcept { return m_text_color; }
    bool isUsingDefaultTextColor() const noexcept { return m_use_default_text_color; }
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
        theme.setMutedColor(k_default_muted_color)
            .setSectionColor(SectionKind::eTimestamp, rgb(0x52827A))
            .setSectionColor(SectionKind::eThreadId, rgb(0x8892BF))
            .setSectionColor(SectionKind::eLoggerName, rgb(0x56B6C2))
            .setSectionColor(SectionKind::eSourceLocation, rgb(0x8A78A8))
            .setSectionColor(SectionKind::eLiteral, rgb(0x5C6370))
            .setLevelPalette(Level::eTrace, Palette {rgb(0x80848E)})
            .setLevelPalette(Level::eDebug, Palette {rgb(0x56B6C2), rgb(0x61AFEF)})
            .setLevelPalette(Level::eInfo, Palette {rgb(0x61AFEF), rgb(0x72E3B2)})
            .setLevelPalette(Level::eWarn, Palette {rgb(0xE5C07B), rgb(0xD19A66)})
            .setLevelPalette(Level::eError, Palette {rgb(0xE06C75)})
            .setLevelPalette(Level::eCritical, Palette {rgb(0xFF5572), rgb(0xFF88A8)})
            .setRainbowPalette(Palette {rgb(0xFF6B8B), rgb(0xFFA95E), rgb(0xFFE066), rgb(0x7BE495), rgb(0x56CFE1), rgb(0x8E94F2), rgb(0xE07BE0)})
            .setAccentPalette(Palette {rgb(0x61AFEF), rgb(0xC678DD)});
        return theme;
    }
private:
    Rgb m_muted_color = k_default_muted_color;
    Rgb m_text_color = k_default_text_color;
    bool m_use_default_text_color = true;
    bool m_rainbow_quoted_strings = false;
    std::array<Palette, k_loggable_level_count> m_level_palettes {};
    std::array<Palette, k_section_kind_count> m_section_palettes {};
    Palette m_rainbow_palette {};
    Palette m_accent_palette {};
};

} // namespace lcf::log
