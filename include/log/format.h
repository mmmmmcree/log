#pragma once

#include <log/color.h>
#include <log/config/macros.h>
#include <log/declarations/enums.h>
#include <log/declarations/structs.h>
#include <log/export.h>

#include <initializer_list>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

LCF_LOG_EXPORT
namespace lcf::log {

class SectionOptions
{
public:
    ~SectionOptions() noexcept = default;
    SectionOptions() = default;
    explicit SectionOptions(SectionKind kind) :
        m_kind(kind),
        m_format(default_format_for(kind)) {}
    SectionOptions(SectionKind kind, std::string format) :
        m_kind(kind),
        m_format(std::move(format)) {}
    SectionOptions(const SectionOptions &) = default;
    SectionOptions(SectionOptions &&) noexcept = default;
    SectionOptions & operator=(const SectionOptions &) = default;
    SectionOptions & operator=(SectionOptions &&) noexcept = default;
public:
    SectionOptions & setKind(SectionKind kind) noexcept
    {
        m_kind = kind;
        if (m_kind == SectionKind::eMessage) { m_enabled = true; }
        return *this;
    }
    // Every section except eMessage is optional; eMessage always remains enabled.
    SectionOptions & setEnabled(bool enabled) noexcept
    {
        m_enabled = (m_kind == SectionKind::eMessage) ? true : enabled;
        return *this;
    }
    SectionOptions & setFormat(std::string format) { m_format = std::move(format); return *this; }
    SectionOptions & setColorMode(SectionColorMode mode) noexcept { m_color_mode = mode; return *this; }
    SectionOptions & setColor(Rgb color)
    {
        m_color_mode = SectionColorMode::eSolid;
        m_palette = Palette {color};
        return *this;
    }
    SectionOptions & setPalette(std::span<const Rgb> stops)
    {
        m_color_mode = SectionColorMode::eGradient;
        m_palette.assign(stops.begin(), stops.end());
        return *this;
    }
    SectionOptions & setPalette(Palette stops)
    {
        m_color_mode = SectionColorMode::eGradient;
        m_palette = std::move(stops);
        return *this;
    }
    SectionOptions & resetColor() noexcept
    {
        m_color_mode = SectionColorMode::eAuto;
        m_palette.clear();
        return *this;
    }
    SectionOptions & setBold(bool bold) noexcept { m_bold = bold; return *this; }
    SectionOptions & clearBold() noexcept { m_bold.reset(); return *this; }
public:
    SectionKind getKind() const noexcept { return m_kind; }
    bool isRequired() const noexcept { return m_kind == SectionKind::eMessage; }
    bool isOptional() const noexcept { return m_kind != SectionKind::eMessage; }
    bool isEnabled() const noexcept { return m_kind == SectionKind::eMessage or m_enabled; }
    const std::string & getFormat() const noexcept { return m_format; }
    SectionColorMode getColorMode() const noexcept { return m_color_mode; }
    Rgb getColor() const noexcept { return m_palette.empty() ? Rgb {} : m_palette.front(); }
    std::span<const Rgb> getPalette() const noexcept { return m_palette; }
    std::optional<bool> getBoldOverride() const noexcept { return m_bold; }
    bool isBoldFor(Level level) const noexcept
    {
        if (m_bold.has_value()) { return *m_bold; }
        return m_kind == SectionKind::eLevel and level >= Level::eWarn;
    }
public:
    static constexpr std::string_view default_format_for(SectionKind kind) noexcept
    {
        switch (kind) {
            case SectionKind::eTimestamp:      return "[{Y}-{m}-{d} {H}:{M}:{S}.{ms}]";
            case SectionKind::eThreadId:       return "[tid:{}]";
            case SectionKind::eLoggerName:     return "[{}]";
            case SectionKind::eLevel:          return "[{:5}]";
            case SectionKind::eMessage:        return "{}";
            case SectionKind::eSourceLocation: return "({}:{})";
            case SectionKind::eLiteral:        return {};
        }
        return {};
    }

    static SectionOptions timestamp(std::string format = std::string {default_format_for(SectionKind::eTimestamp)})
    { return SectionOptions {SectionKind::eTimestamp, std::move(format)}; }

    static SectionOptions thread_id(std::string format = std::string {default_format_for(SectionKind::eThreadId)})
    { return SectionOptions {SectionKind::eThreadId, std::move(format)}; }

    static SectionOptions logger_name(std::string format = std::string {default_format_for(SectionKind::eLoggerName)})
    { return SectionOptions {SectionKind::eLoggerName, std::move(format)}; }

    static SectionOptions level(std::string format = std::string {default_format_for(SectionKind::eLevel)})
    { return SectionOptions {SectionKind::eLevel, std::move(format)}; }

    static SectionOptions message(std::string format = std::string {default_format_for(SectionKind::eMessage)})
    { return SectionOptions {SectionKind::eMessage, std::move(format)}; }

    static SectionOptions source_location(std::string format = std::string {default_format_for(SectionKind::eSourceLocation)})
    { return SectionOptions {SectionKind::eSourceLocation, std::move(format)}; }

    static SectionOptions literal(std::string text)
    { return SectionOptions {SectionKind::eLiteral, std::move(text)}; }
private:
    SectionKind m_kind = SectionKind::eMessage;
    bool m_enabled = true;
    std::string m_format {default_format_for(SectionKind::eMessage)};
    SectionColorMode m_color_mode = SectionColorMode::eAuto;
    Palette m_palette {};
    std::optional<bool> m_bold {};
};

class FormatOptions
{
public:
    ~FormatOptions() noexcept = default;
    FormatOptions() : m_sections(default_sections()) {}
    FormatOptions(const FormatOptions &) = default;
    FormatOptions(FormatOptions &&) noexcept = default;
    FormatOptions & operator=(const FormatOptions &) = default;
    FormatOptions & operator=(FormatOptions &&) noexcept = default;
public:
    FormatOptions & setSeparator(std::string separator) { m_separator = std::move(separator); return *this; }
    FormatOptions & setSections(std::vector<SectionOptions> sections)
    {
        m_sections = std::move(sections);
        this->normalizeRequiredMessage();
        return *this;
    }
    FormatOptions & setSections(std::initializer_list<SectionOptions> sections)
    {
        m_sections.assign(sections.begin(), sections.end());
        this->normalizeRequiredMessage();
        return *this;
    }
    FormatOptions & addSection(SectionOptions section)
    {
        m_sections.push_back(std::move(section));
        return *this;
    }
    FormatOptions & clearSections() noexcept
    {
        m_sections.clear();
        return *this;
    }
    FormatOptions & setSectionOrder(std::span<const SectionKind> order)
    {
        std::vector<SectionOptions> next;
        next.reserve(order.size() + 1);
        for (const SectionKind kind : order) {
            if (const auto * existing_p = this->findSection(kind)) {
                SectionOptions copy = *existing_p;
                copy.setEnabled(true);
                next.push_back(std::move(copy));
            } else {
                next.push_back(SectionOptions {kind});
            }
        }
        m_sections = std::move(next);
        this->normalizeRequiredMessage();
        return *this;
    }
    FormatOptions & setSectionOrder(std::initializer_list<SectionKind> order)
    {
        return this->setSectionOrder(std::span<const SectionKind> {order.begin(), order.size()});
    }
    // Disabling eMessage is ignored so user log output is always emitted.
    FormatOptions & setSectionEnabled(SectionKind kind, bool enabled)
    {
        if (kind == SectionKind::eMessage) {
            this->ensureSection(SectionKind::eMessage).setEnabled(true);
            return *this;
        }
        if (auto * section_p = this->findSection(kind)) {
            section_p->setEnabled(enabled);
        } else if (enabled) {
            m_sections.push_back(SectionOptions {kind});
        }
        return *this;
    }
    FormatOptions & setSectionFormat(SectionKind kind, std::string format)
    {
        this->ensureSection(kind).setFormat(std::move(format));
        return *this;
    }
    FormatOptions & setSectionColorMode(SectionKind kind, SectionColorMode mode)
    {
        this->ensureSection(kind).setColorMode(mode);
        return *this;
    }
    FormatOptions & setSectionColor(SectionKind kind, Rgb color)
    {
        this->ensureSection(kind).setColor(color);
        return *this;
    }
    FormatOptions & setSectionPalette(SectionKind kind, std::span<const Rgb> stops)
    {
        this->ensureSection(kind).setPalette(stops);
        return *this;
    }
    FormatOptions & setSectionPalette(SectionKind kind, Palette stops)
    {
        this->ensureSection(kind).setPalette(std::move(stops));
        return *this;
    }
    FormatOptions & setSectionBold(SectionKind kind, bool bold)
    {
        this->ensureSection(kind).setBold(bold);
        return *this;
    }
    FormatOptions & clearSectionBold(SectionKind kind)
    {
        if (auto * section_p = this->findSection(kind)) { section_p->clearBold(); }
        return *this;
    }
    SectionOptions * findSection(SectionKind kind) noexcept
    {
        for (auto & section : m_sections) {
            if (section.getKind() == kind) { return &section; }
        }
        return nullptr;
    }
public:
    const std::string & getSeparator() const noexcept { return m_separator; }
    std::span<const SectionOptions> getSections() const noexcept { return m_sections; }
    const SectionOptions * findSection(SectionKind kind) const noexcept
    {
        for (const auto & section : m_sections) {
            if (section.getKind() == kind) { return &section; }
        }
        return nullptr;
    }
    bool isSectionEnabled(SectionKind kind) const noexcept
    {
        if (kind == SectionKind::eMessage) { return true; }
        const auto * section_p = this->findSection(kind);
        return section_p != nullptr and section_p->isEnabled();
    }
public:
    // Default layout keeps fixed-width metadata first and places variable-length source_location at the end.
    static FormatOptions make_default() { return FormatOptions {}; }

    static FormatOptions make_default_file()
    {
        FormatOptions opts;
        opts.setSectionEnabled(SectionKind::eSourceLocation, true);
        return opts;
    }

    static FormatOptions from_sections(std::initializer_list<SectionOptions> sections, std::string separator = " ")
    {
        FormatOptions opts;
        opts.setSeparator(std::move(separator));
        opts.setSections(sections);
        return opts;
    }
private:
    static std::vector<SectionOptions> default_sections()
    {
        return {
            SectionOptions::timestamp(),
            SectionOptions::thread_id().setEnabled(false),
            SectionOptions::logger_name(),
            SectionOptions::level(),
            SectionOptions::message(),
            SectionOptions::source_location().setEnabled(false),
        };
    }

    void normalizeRequiredMessage()
    {
        bool has_message = false;
        for (auto & section : m_sections) {
            if (section.getKind() == SectionKind::eMessage) {
                section.setEnabled(true);
                has_message = true;
            }
        }
        if (not has_message) {
            m_sections.push_back(SectionOptions::message());
        }
    }

    SectionOptions & ensureSection(SectionKind kind)
    {
        if (auto * section_p = this->findSection(kind)) { return *section_p; }
        m_sections.push_back(SectionOptions {kind});
        return m_sections.back();
    }
private:
    std::string m_separator = " ";
    std::vector<SectionOptions> m_sections {};
};

LCF_LOG_API std::string format_record_plain(const Record & record, const FormatOptions & options = {});

LCF_LOG_API std::string format_record_ansi(
    const Record & record,
    const FormatOptions & options = {},
    const Theme & theme = Theme::make_default());

} // namespace lcf::log
