#pragma once

#include <log/config/macros.h>
#include <log/declarations/enums.h>
#include <log/declarations/structs.h>
#include <log/export.h>

#include <array>
#include <span>
#include <string>
#include <string_view>
#include <utility>

LCF_LOG_EXPORT
namespace lcf::log {

class Theme
{
public:
    ~Theme() noexcept = default;
    Theme() = default;
    Theme(const Theme &) = default;
    Theme(Theme &&) noexcept = default;
    Theme & operator=(const Theme &) = default;
    Theme & operator=(Theme &&) noexcept = default;
public:
    Theme & setMutedColor(Rgb color) noexcept { m_muted = color; return *this; }
    Theme & setTextColor(Rgb color) noexcept
    {
        m_text = color;
        m_use_default_text_color = false;
        return *this;
    }
    Theme & setUseDefaultTextColor(bool enable) noexcept { m_use_default_text_color = enable; return *this; }
    Theme & setRainbowQuotedStrings(bool enable) noexcept { m_rainbow_quoted_strings = enable; return *this; }
    Theme & setLevelPalette(Level level, std::span<const Rgb> stops)
    {
        const auto idx = level_index(level);
        if (idx < m_level_palettes.size()) { m_level_palettes[idx].assign(stops.begin(), stops.end()); }
        return *this;
    }
    Theme & setLevelPalette(Level level, Palette stops)
    {
        const auto idx = level_index(level);
        if (idx < m_level_palettes.size()) { m_level_palettes[idx] = std::move(stops); }
        return *this;
    }
    Theme & setRainbowPalette(std::span<const Rgb> stops)
    {
        m_rainbow_palette.assign(stops.begin(), stops.end());
        return *this;
    }
    Theme & setRainbowPalette(Palette stops) { m_rainbow_palette = std::move(stops); return *this; }
    Theme & setAccentPalette(std::span<const Rgb> stops)
    {
        m_accent_palette.assign(stops.begin(), stops.end());
        return *this;
    }
    Theme & setAccentPalette(Palette stops) { m_accent_palette = std::move(stops); return *this; }
    Theme & setSectionColor(SectionKind kind, Rgb color)
    {
        const auto idx = section_index(kind);
        if (idx < m_section_palettes.size()) { m_section_palettes[idx] = Palette {color}; }
        return *this;
    }
    Theme & setSectionPalette(SectionKind kind, std::span<const Rgb> stops)
    {
        const auto idx = section_index(kind);
        if (idx < m_section_palettes.size()) { m_section_palettes[idx].assign(stops.begin(), stops.end()); }
        return *this;
    }
    Theme & setSectionPalette(SectionKind kind, Palette stops)
    {
        const auto idx = section_index(kind);
        if (idx < m_section_palettes.size()) { m_section_palettes[idx] = std::move(stops); }
        return *this;
    }
    Theme & clearSectionPalette(SectionKind kind) noexcept
    {
        const auto idx = section_index(kind);
        if (idx < m_section_palettes.size()) { m_section_palettes[idx].clear(); }
        return *this;
    }
public:
    Rgb getMutedColor() const noexcept { return m_muted; }
    Rgb getTextColor() const noexcept { return m_text; }
    bool usesDefaultTextColor() const noexcept { return m_use_default_text_color; }
    bool hasRainbowQuotedStrings() const noexcept { return m_rainbow_quoted_strings; }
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
    std::span<const Rgb> getRainbowPalette() const noexcept { return m_rainbow_palette; }
    std::span<const Rgb> getAccentPalette() const noexcept { return m_accent_palette; }
public:
    static Theme make_default()
    {
        Theme theme;
        theme.setMutedColor(rgb(0x737A86))
            .setSectionColor(SectionKind::eTimestamp, rgb(0x737A86))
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
            .setRainbowPalette(Palette {
                rgb(0xFF6B8B), rgb(0xFFA95E), rgb(0xFFE066),
                rgb(0x7BE495), rgb(0x56CFE1), rgb(0x8E94F2), rgb(0xE07BE0),
            })
            .setAccentPalette(Palette {rgb(0x61AFEF), rgb(0xC678DD)});
        return theme;
    }
private:
    Rgb m_muted = rgb(0x737A86);
    Rgb m_text = rgb(0xABB2BF);
    bool m_use_default_text_color = true;
    bool m_rainbow_quoted_strings = false;
    std::array<Palette, 6> m_level_palettes {};
    std::array<Palette, k_section_kind_count> m_section_palettes {};
    Palette m_rainbow_palette {};
    Palette m_accent_palette {};
};

LCF_LOG_API Rgb sample_palette(std::span<const Rgb> stops, double t, bool wrap = false) noexcept;

LCF_LOG_API std::string apply_gradient_ansi(
    std::string_view utf8_text,
    std::span<const Rgb> stops,
    bool bold = false,
    double phase_shift = 0.0,
    bool wrap = false);

LCF_LOG_API std::string apply_color_ansi(std::string_view utf8_text, Rgb color, bool bold = false);

} // namespace lcf::log
