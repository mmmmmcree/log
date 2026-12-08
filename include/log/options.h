#pragma once

#include <log/AnySink.h>
#include <log/AnyWakeableRef.h>
#include <log/Theme.h>
#include <log/config/defaults.h>
#include <log/config/macros.h>
#include <log/declarations/enums.h>
#include <log/declarations/structs.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <initializer_list>
#include <memory>
#include <memory_resource>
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
    using Self = SectionOptions;
public:
    ~SectionOptions() noexcept = default;
    SectionOptions() = default;
    explicit SectionOptions(SectionKind kind) : m_kind(kind), m_format(default_format_for(kind)) {}
    SectionOptions(SectionKind kind, std::string_view format) : m_kind(kind), m_format(format) {}
    SectionOptions(const SectionOptions &) = default;
    SectionOptions(SectionOptions &&) noexcept = default;
    SectionOptions & operator=(const SectionOptions &) = default;
    SectionOptions & operator=(SectionOptions &&) noexcept = default;
public:
    Self & setKind(SectionKind kind) noexcept
    {
        m_kind = kind;
        if (m_kind == SectionKind::eMessage) { m_enabled = true; }
        return *this;
    }
    // Every section except eMessage is optional; eMessage always remains enabled.
    Self & setEnabled(bool enabled) noexcept
    {
        m_enabled = (m_kind == SectionKind::eMessage) ? true : enabled;
        return *this;
    }
    Self & setFormat(std::string_view format) { m_format.assign(format); return *this; }
    Self & setColorMode(SectionColorMode mode) noexcept { m_color_mode = mode; return *this; }
    Self & setColor(Rgb color)
    {
        m_color_mode = SectionColorMode::eSolid;
        m_palette = Palette {color};
        return *this;
    }
    Self & setPalette(std::span<const Rgb> stops)
    {
        m_color_mode = SectionColorMode::eGradient;
        m_palette.assign(stops.begin(), stops.end());
        return *this;
    }
    Self & setPalette(Palette stops)
    {
        m_color_mode = SectionColorMode::eGradient;
        m_palette = std::move(stops);
        return *this;
    }
    Self & resetColor() noexcept
    {
        m_color_mode = SectionColorMode::eAuto;
        m_palette.clear();
        return *this;
    }
    Self & setBold(bool bold) noexcept { m_bold = bold; return *this; }
    Self & clearBold() noexcept { m_bold.reset(); return *this; }
public:
    [[nodiscard]] SectionKind getKind() const noexcept { return m_kind; }
    [[nodiscard]] bool isRequired() const noexcept { return m_kind == SectionKind::eMessage; }
    [[nodiscard]] bool isOptional() const noexcept { return m_kind != SectionKind::eMessage; }
    [[nodiscard]] bool isEnabled() const noexcept { return m_kind == SectionKind::eMessage or m_enabled; }
    [[nodiscard]] std::string_view getFormat() const noexcept { return m_format; }
    [[nodiscard]] SectionColorMode getColorMode() const noexcept { return m_color_mode; }
    [[nodiscard]] std::optional<Rgb> getColor() const noexcept
    { return m_palette.empty() ? std::nullopt : std::optional<Rgb> {m_palette.front()}; }
    [[nodiscard]] std::span<const Rgb> getPalette() const noexcept { return m_palette; }
    [[nodiscard]] std::optional<bool> getBoldOverride() const noexcept { return m_bold; }
    [[nodiscard]] bool isBoldFor(Level level) const noexcept
    {
        if (m_bold.has_value()) { return *m_bold; }
        return m_kind == SectionKind::eLevel and level >= Level::eWarn;
    }
public:
    [[nodiscard]] static constexpr std::string_view default_format_for(SectionKind kind) noexcept
    {
        constexpr std::array<std::string_view, k_section_kind_count> k_formats {
            "[{Y}-{m}-{d} {H}:{M}:{S}.{ms}]",
            "[tid:{}]",
            "[{}]",
            "[{:5}]",
            "{}",
            "({}:{})",
            {},
        };
        const auto idx = section_index(kind);
        return idx < k_formats.size() ? k_formats[idx] : std::string_view {};
    }
    [[nodiscard]] static SectionOptions timestamp(std::string_view format = default_format_for(SectionKind::eTimestamp))
    { return SectionOptions {SectionKind::eTimestamp, format}; }
    [[nodiscard]] static SectionOptions thread_id(std::string_view format = default_format_for(SectionKind::eThreadId))
    { return SectionOptions {SectionKind::eThreadId, format}; }
    [[nodiscard]] static SectionOptions logger_name(std::string_view format = default_format_for(SectionKind::eLoggerName))
    { return SectionOptions {SectionKind::eLoggerName, format}; }
    [[nodiscard]] static SectionOptions level(std::string_view format = default_format_for(SectionKind::eLevel))
    { return SectionOptions {SectionKind::eLevel, format}; }
    [[nodiscard]] static SectionOptions message(std::string_view format = default_format_for(SectionKind::eMessage))
    { return SectionOptions {SectionKind::eMessage, format}; }
    [[nodiscard]] static SectionOptions source_location(std::string_view format = default_format_for(SectionKind::eSourceLocation))
    { return SectionOptions {SectionKind::eSourceLocation, format}; }
    [[nodiscard]] static SectionOptions literal(std::string_view text)
    { return SectionOptions {SectionKind::eLiteral, text}; }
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
    using Self = FormatOptions;
public:
    ~FormatOptions() noexcept = default;
    FormatOptions() : m_sections(default_sections()) {}
    FormatOptions(const FormatOptions &) = default;
    FormatOptions(FormatOptions &&) noexcept = default;
    FormatOptions & operator=(const FormatOptions &) = default;
    FormatOptions & operator=(FormatOptions &&) noexcept = default;
public:
    Self & setSeparator(std::string_view separator) { m_separator.assign(separator); return *this; }
    Self & setSections(std::vector<SectionOptions> sections)
    {
        m_sections = std::move(sections);
        this->normalizeRequiredMessage();
        return *this;
    }
    Self & setSections(std::initializer_list<SectionOptions> sections)
    {
        m_sections.assign(sections.begin(), sections.end());
        this->normalizeRequiredMessage();
        return *this;
    }
    Self & addSection(SectionOptions section)
    {
        m_sections.push_back(std::move(section));
        return *this;
    }
    Self & clearSections() noexcept
    {
        m_sections.clear();
        return *this;
    }
    Self & setSectionOrder(std::span<const SectionKind> order)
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
    Self & setSectionOrder(std::initializer_list<SectionKind> order)
    {
        return this->setSectionOrder(std::span<const SectionKind> {order.begin(), order.size()});
    }
    Self & setSectionEnabled(SectionKind kind, bool enabled)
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
    Self & setSectionFormat(SectionKind kind, std::string_view format)
    {
        this->ensureSection(kind).setFormat(format);
        return *this;
    }
    Self & setSectionColorMode(SectionKind kind, SectionColorMode mode)
    {
        this->ensureSection(kind).setColorMode(mode);
        return *this;
    }
    Self & setSectionColor(SectionKind kind, Rgb color)
    {
        this->ensureSection(kind).setColor(color);
        return *this;
    }
    Self & setSectionPalette(SectionKind kind, std::span<const Rgb> stops)
    {
        this->ensureSection(kind).setPalette(stops);
        return *this;
    }
    Self & setSectionPalette(SectionKind kind, Palette stops)
    {
        this->ensureSection(kind).setPalette(std::move(stops));
        return *this;
    }
    Self & setSectionBold(SectionKind kind, bool bold)
    {
        this->ensureSection(kind).setBold(bold);
        return *this;
    }
    Self & clearSectionBold(SectionKind kind)
    {
        if (auto * section_p = this->findSection(kind)) { section_p->clearBold(); }
        return *this;
    }
    [[nodiscard]] SectionOptions * findSection(SectionKind kind) noexcept
    {
        const auto it = std::ranges::find(m_sections, kind, &SectionOptions::getKind);
        return it != m_sections.end() ? std::to_address(it) : nullptr;
    }
public:
    [[nodiscard]] std::string_view getSeparator() const noexcept { return m_separator; }
    [[nodiscard]] std::span<const SectionOptions> getSections() const noexcept { return m_sections; }
    [[nodiscard]] const SectionOptions * findSection(SectionKind kind) const noexcept
    {
        const auto it = std::ranges::find(m_sections, kind, &SectionOptions::getKind);
        return it != m_sections.end() ? std::to_address(it) : nullptr;
    }
    [[nodiscard]] bool isSectionEnabled(SectionKind kind) const noexcept
    {
        if (kind == SectionKind::eMessage) { return true; }
        const auto * section_p = this->findSection(kind);
        return section_p != nullptr and section_p->isEnabled();
    }
public:
    [[nodiscard]] static FormatOptions make_default() { return FormatOptions {}; }
    [[nodiscard]] static FormatOptions make_default_file()
    {
        FormatOptions opts;
        opts.setSectionEnabled(SectionKind::eSourceLocation, true);
        return opts;
    }
    [[nodiscard]] static FormatOptions from_sections(std::initializer_list<SectionOptions> sections, std::string_view separator = config::k_default_separator)
    {
        FormatOptions opts;
        opts.setSeparator(separator);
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
        if (not has_message) { m_sections.push_back(SectionOptions::message()); }
    }
    SectionOptions & ensureSection(SectionKind kind)
    {
        if (auto * section_p = this->findSection(kind)) { return *section_p; }
        m_sections.push_back(SectionOptions {kind});
        return m_sections.back();
    }
private:
    std::string m_separator {config::k_default_separator};
    std::vector<SectionOptions> m_sections {};
};

class ConsoleSinkOptions
{
    using Self = ConsoleSinkOptions;
public:
    ~ConsoleSinkOptions() noexcept = default;
    ConsoleSinkOptions() = default;
    ConsoleSinkOptions(const ConsoleSinkOptions &) = default;
    ConsoleSinkOptions(ConsoleSinkOptions &&) noexcept = default;
    ConsoleSinkOptions & operator=(const ConsoleSinkOptions &) = default;
    ConsoleSinkOptions & operator=(ConsoleSinkOptions &&) noexcept = default;
public:
    Self & setTarget(ConsoleTarget target) noexcept { m_target = target; return *this; }
    Self & setColorMode(ColorMode mode) noexcept { m_color_mode = mode; return *this; }
    Self & setTheme(Theme theme) { m_theme = std::move(theme); return *this; }
    Self & setFormat(FormatOptions format) { m_format = std::move(format); return *this; }
    FormatOptions & format()
    {
        if (not m_format.has_value()) { m_format = FormatOptions::make_default(); }
        return *m_format;
    }
    Self & setLevel(Level level) noexcept { m_level = level; return *this; }
    Self & setSectionEnabled(SectionKind kind, bool enabled)
    {
        this->format().setSectionEnabled(kind, enabled);
        return *this;
    }
public:
    [[nodiscard]] ConsoleTarget getTarget() const noexcept { return m_target; }
    [[nodiscard]] ColorMode getColorMode() const noexcept { return m_color_mode; }
    [[nodiscard]] Level getLevel() const noexcept { return m_level; }
    [[nodiscard]] bool hasCustomTheme() const noexcept { return m_theme.has_value(); }
    [[nodiscard]] const std::optional<Theme> & getTheme() const noexcept { return m_theme; }
    [[nodiscard]] bool hasCustomFormat() const noexcept { return m_format.has_value(); }
    [[nodiscard]] const std::optional<FormatOptions> & getFormat() const noexcept { return m_format; }
    [[nodiscard]] bool isSectionEnabled(SectionKind kind) const noexcept
    {
        if (m_format.has_value()) { return m_format->isSectionEnabled(kind); }
        return kind == SectionKind::eTimestamp or kind == SectionKind::eLoggerName
            or kind == SectionKind::eLevel or kind == SectionKind::eMessage;
    }
private:
    ConsoleTarget m_target = ConsoleTarget::eStdout;
    ColorMode m_color_mode = ColorMode::eAuto;
    Level m_level = config::k_default_sink_level;
    std::optional<Theme> m_theme {};
    std::optional<FormatOptions> m_format {};
};

class FileSinkOptions
{
    using Self = FileSinkOptions;
public:
    ~FileSinkOptions() noexcept = default;
    FileSinkOptions() = default;
    explicit FileSinkOptions(std::string_view path) : m_path(path) {}
    FileSinkOptions(const FileSinkOptions &) = default;
    FileSinkOptions(FileSinkOptions &&) noexcept = default;
    FileSinkOptions & operator=(const FileSinkOptions &) = default;
    FileSinkOptions & operator=(FileSinkOptions &&) noexcept = default;
public:
    Self & setPath(std::string_view path) { m_path.assign(path); return *this; }
    Self & setLevel(Level level) noexcept { m_level = level; return *this; }
    Self & setTruncate(bool truncate) noexcept { m_truncate = truncate; return *this; }
    Self & setFlushLevel(Level level) noexcept { m_flush_level = level; return *this; }
    Self & setFlushOnWrite(bool flush_on_write) noexcept
    {
        m_flush_level = flush_on_write ? Level::eTrace : Level::eOff;
        return *this;
    }
    Self & setFormat(FormatOptions format) { m_format = std::move(format); return *this; }
    FormatOptions & format()
    {
        if (not m_format.has_value()) { m_format = FormatOptions::make_default_file(); }
        return *m_format;
    }
    Self & setSectionEnabled(SectionKind kind, bool enabled)
    {
        this->format().setSectionEnabled(kind, enabled);
        return *this;
    }
public:
    [[nodiscard]] std::string_view getPath() const noexcept { return m_path; }
    [[nodiscard]] Level getLevel() const noexcept { return m_level; }
    [[nodiscard]] bool isTruncating() const noexcept { return m_truncate; }
    [[nodiscard]] Level getFlushLevel() const noexcept { return m_flush_level.value_or(config::k_default_file_flush_level); }
    [[nodiscard]] bool hasCustomFlushLevel() const noexcept { return m_flush_level.has_value(); }
    [[nodiscard]] bool isFlushingOnWrite() const noexcept { return this->getFlushLevel() == Level::eTrace; }
    [[nodiscard]] bool hasCustomFormat() const noexcept { return m_format.has_value(); }
    [[nodiscard]] const std::optional<FormatOptions> & getFormat() const noexcept { return m_format; }
    [[nodiscard]] bool isSectionEnabled(SectionKind kind) const noexcept
    {
        if (m_format.has_value()) { return m_format->isSectionEnabled(kind); }
        return kind == SectionKind::eTimestamp or kind == SectionKind::eLoggerName
            or kind == SectionKind::eLevel or kind == SectionKind::eMessage
            or kind == SectionKind::eSourceLocation;
    }
private:
    std::string m_path {};
    Level m_level = config::k_default_sink_level;
    bool m_truncate = false;
    std::optional<Level> m_flush_level {};
    std::optional<FormatOptions> m_format {};
};

class LogOptions
{
    using Self = LogOptions;
public:
    static constexpr std::size_t k_default_queue_capacity = config::k_default_queue_capacity;
    static constexpr std::size_t k_default_batch_capacity = config::k_default_batch_capacity;
    static constexpr std::size_t k_default_max_message_bytes = config::k_default_max_message_bytes;
    static constexpr std::size_t k_default_max_line_bytes = config::k_default_max_line_bytes;
public:
    ~LogOptions() noexcept = default;
    LogOptions() = default;
    LogOptions(const LogOptions &) = default;
    LogOptions(LogOptions &&) noexcept = default;
    LogOptions & operator=(const LogOptions &) = default;
    LogOptions & operator=(LogOptions &&) noexcept = default;
public:
    Self & setLoggerName(std::string_view name) { m_logger_name.assign(name); return *this; }
    Self & setLevel(Level level) noexcept { m_level = level; return *this; }
    Self & setFlushLevel(Level level) noexcept { m_flush_level = level; return *this; }
    Self & setDispatchMode(DispatchMode mode) noexcept { m_dispatch_mode = mode; return *this; }
    Self & setQueueCapacity(std::size_t capacity) noexcept { m_queue_capacity = capacity; return *this; }
    Self & setBatchCapacity(std::size_t capacity) noexcept { m_batch_capacity = capacity; return *this; }
    Self & setMaxMessageBytes(std::size_t bytes) noexcept { m_max_message_bytes = bytes; return *this; }
    Self & setMaxLineBytes(std::size_t bytes) noexcept { m_max_line_bytes = bytes; return *this; }
    Self & setMaxSinkCount(std::size_t count) noexcept { m_max_sink_count = count; return *this; }
    Self & setOverflowPolicy(OverflowPolicy policy) noexcept { m_overflow_policy = policy; return *this; }
    Self & setWakeTarget(AnyWakeableRef wake_target) noexcept { m_wake_target = wake_target; return *this; }
    // Borrowed PMR resource must outlive Logger (or LogGuard / shutdown() for the global logger).
    Self & setMemoryResource(std::pmr::memory_resource & resource) noexcept
    { m_memory_resource_p = std::addressof(resource); return *this; }
    Self & setTheme(Theme theme) { m_theme = std::move(theme); return *this; }
    Self & setFormat(FormatOptions format) { m_format = std::move(format); return *this; }
    FormatOptions & format()
    {
        if (not m_format.has_value()) { m_format = FormatOptions::make_default(); }
        return *m_format;
    }
    Self & setConsoleOptions(ConsoleSinkOptions options) { m_console_options = std::move(options); return *this; }
    Self & disableConsole() noexcept { m_console_options.reset(); return *this; }
    Self & addFile(FileSinkOptions options) { m_file_options.push_back(std::move(options)); return *this; }
    Self & addSink(AnySink sink)
    {
        if (sink) { m_extra_sinks.push_back(std::move(sink)); }
        return *this;
    }
public:
    [[nodiscard]] std::string_view getLoggerName() const noexcept { return m_logger_name; }
    [[nodiscard]] Level getLevel() const noexcept { return m_level; }
    [[nodiscard]] bool hasFlushLevel() const noexcept { return m_flush_level.has_value(); }
    [[nodiscard]] const std::optional<Level> & getFlushLevel() const noexcept { return m_flush_level; }
    [[nodiscard]] DispatchMode getDispatchMode() const noexcept { return m_dispatch_mode; }
    [[nodiscard]] std::size_t getQueueCapacity() const noexcept { return m_queue_capacity; }
    [[nodiscard]] std::size_t getBatchCapacity() const noexcept { return m_batch_capacity; }
    [[nodiscard]] std::size_t getMaxMessageBytes() const noexcept { return m_max_message_bytes; }
    [[nodiscard]] std::size_t getMaxLineBytes() const noexcept { return m_max_line_bytes; }
    [[nodiscard]] std::size_t getMaxSinkCount() const noexcept { return m_max_sink_count; }
    [[nodiscard]] OverflowPolicy getOverflowPolicy() const noexcept { return m_overflow_policy; }
    [[nodiscard]] AnyWakeableRef getWakeTarget() const noexcept { return m_wake_target; }
    [[nodiscard]] std::pmr::memory_resource & getMemoryResource() const noexcept
    { return m_memory_resource_p ? *m_memory_resource_p : *std::pmr::get_default_resource(); }
    [[nodiscard]] bool hasTheme() const noexcept { return m_theme.has_value(); }
    [[nodiscard]] const std::optional<Theme> & getTheme() const noexcept { return m_theme; }
    [[nodiscard]] bool hasFormat() const noexcept { return m_format.has_value(); }
    [[nodiscard]] const std::optional<FormatOptions> & getFormat() const noexcept { return m_format; }
    [[nodiscard]] bool hasConsole() const noexcept { return m_console_options.has_value(); }
    [[nodiscard]] const std::optional<ConsoleSinkOptions> & getConsoleOptions() const noexcept { return m_console_options; }
    [[nodiscard]] std::span<const FileSinkOptions> getFileOptions() const noexcept { return m_file_options; }
    [[nodiscard]] std::span<const AnySink> getExtraSinks() const noexcept { return m_extra_sinks; }
private:
    std::string m_logger_name {config::k_default_logger_name};
    Level m_level = config::k_default_level;
    std::optional<Level> m_flush_level {};
    DispatchMode m_dispatch_mode = config::k_default_dispatch_mode;
    std::size_t m_queue_capacity = k_default_queue_capacity;
    std::size_t m_batch_capacity = k_default_batch_capacity;
    std::size_t m_max_message_bytes = k_default_max_message_bytes;
    std::size_t m_max_line_bytes = k_default_max_line_bytes;
    std::size_t m_max_sink_count = 0;
    OverflowPolicy m_overflow_policy = config::k_default_overflow_policy;
    AnyWakeableRef m_wake_target {};
    std::pmr::memory_resource * m_memory_resource_p = nullptr;
    std::optional<Theme> m_theme {};
    std::optional<FormatOptions> m_format {};
    std::optional<ConsoleSinkOptions> m_console_options {ConsoleSinkOptions {}};
    std::vector<FileSinkOptions> m_file_options {};
    std::vector<AnySink> m_extra_sinks {};
};

} // namespace lcf::log
