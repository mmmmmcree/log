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
    Self & setMutedColor(Rgb color) noexcept { m_muted = color; return *this; }
    Self & setTextColor(Rgb color) noexcept
    {
        m_text = color;
        m_use_default_text_color = false;
        return *this;
    }
    Self & setUseDefaultTextColor(bool enable) noexcept { m_use_default_text_color = enable; return *this; }
    Self & setRainbowQuotedStrings(bool enable) noexcept { m_rainbow_quoted_strings = enable; return *this; }
    Self & setLevelPalette(Level level, std::span<const Rgb> stops)
    {
        const auto idx = level_index(level);
        if (idx < m_level_palettes.size()) { m_level_palettes[idx].assign(stops.begin(), stops.end()); }
        return *this;
    }
    Self & setLevelPalette(Level level, Palette stops)
    {
        const auto idx = level_index(level);
        if (idx < m_level_palettes.size()) { m_level_palettes[idx] = std::move(stops); }
        return *this;
    }
    Self & setRainbowPalette(std::span<const Rgb> stops)
    {
        m_rainbow_palette.assign(stops.begin(), stops.end());
        return *this;
    }
    Self & setRainbowPalette(Palette stops) { m_rainbow_palette = std::move(stops); return *this; }
    Self & setAccentPalette(std::span<const Rgb> stops)
    {
        m_accent_palette.assign(stops.begin(), stops.end());
        return *this;
    }
    Self & setAccentPalette(Palette stops) { m_accent_palette = std::move(stops); return *this; }
    Self & setSectionColor(SectionKind kind, Rgb color)
    {
        const auto idx = section_index(kind);
        if (idx < m_section_palettes.size()) { m_section_palettes[idx] = Palette {color}; }
        return *this;
    }
    Self & setSectionPalette(SectionKind kind, std::span<const Rgb> stops)
    {
        const auto idx = section_index(kind);
        if (idx < m_section_palettes.size()) { m_section_palettes[idx].assign(stops.begin(), stops.end()); }
        return *this;
    }
    Self & setSectionPalette(SectionKind kind, Palette stops)
    {
        const auto idx = section_index(kind);
        if (idx < m_section_palettes.size()) { m_section_palettes[idx] = std::move(stops); }
        return *this;
    }
    Self & clearSectionPalette(SectionKind kind) noexcept
    {
        const auto idx = section_index(kind);
        if (idx < m_section_palettes.size()) { m_section_palettes[idx].clear(); }
        return *this;
    }
public:
    [[nodiscard]] Rgb getMutedColor() const noexcept { return m_muted; }
    [[nodiscard]] Rgb getTextColor() const noexcept { return m_text; }
    [[nodiscard]] bool isUsingDefaultTextColor() const noexcept { return m_use_default_text_color; }
    [[nodiscard]] bool hasRainbowQuotedStrings() const noexcept { return m_rainbow_quoted_strings; }
    [[nodiscard]] std::span<const Rgb> getLevelPalette(Level level) const noexcept
    {
        const auto idx = level_index(level);
        return idx < m_level_palettes.size() ? std::span<const Rgb> {m_level_palettes[idx]} : std::span<const Rgb> {};
    }
    [[nodiscard]] std::span<const Rgb> getSectionPalette(SectionKind kind) const noexcept
    {
        const auto idx = section_index(kind);
        return idx < m_section_palettes.size() ? std::span<const Rgb> {m_section_palettes[idx]} : std::span<const Rgb> {};
    }
    [[nodiscard]] std::span<const Rgb> getRainbowPalette() const noexcept { return m_rainbow_palette; }
    [[nodiscard]] std::span<const Rgb> getAccentPalette() const noexcept { return m_accent_palette; }
public:
    [[nodiscard]] static Theme make_default()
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
    Rgb m_muted = k_default_muted_color;
    Rgb m_text = k_default_text_color;
    bool m_use_default_text_color = true;
    bool m_rainbow_quoted_strings = false;
    std::array<Palette, k_loggable_level_count> m_level_palettes {};
    std::array<Palette, k_section_kind_count> m_section_palettes {};
    Palette m_rainbow_palette {};
    Palette m_accent_palette {};
};

} // namespace lcf::log
