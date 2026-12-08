#pragma once

#include <log/AnySink.h>
#include <log/AnyWakeableRef.h>
#include <log/Theme.h>
#include <log/config/defaults.h>
#include <log/config/macros.h>
#include <log/declarations/concepts.h>
#include <log/declarations/enums.h>
#include <log/declarations/structs.h>
#include <log/export.h>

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
#include <type_traits>
#include <utility>
#include <vector>

LCF_LOG_EXPORT
namespace lcf::log {

class SectionOptions
{
public:
    ~SectionOptions() noexcept = default;
    SectionOptions() = default;
    explicit SectionOptions(SectionKind kind) : m_kind(kind), m_format(default_format_for(kind)) {}
    SectionOptions(SectionKind kind, std::string format) : m_kind(kind), m_format(std::move(format)) {}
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
        const auto it = std::ranges::find(m_sections, kind, &SectionOptions::getKind);
        return it != m_sections.end() ? std::to_address(it) : nullptr;
    }
public:
    const std::string & getSeparator() const noexcept { return m_separator; }
    std::span<const SectionOptions> getSections() const noexcept { return m_sections; }
    const SectionOptions * findSection(SectionKind kind) const noexcept
    {
        const auto it = std::ranges::find(m_sections, kind, &SectionOptions::getKind);
        return it != m_sections.end() ? std::to_address(it) : nullptr;
    }
    bool isSectionEnabled(SectionKind kind) const noexcept
    {
        if (kind == SectionKind::eMessage) { return true; }
        const auto * section_p = this->findSection(kind);
        return section_p != nullptr and section_p->isEnabled();
    }
public:
    static FormatOptions make_default() { return FormatOptions {}; }
    static FormatOptions make_default_file()
    {
        FormatOptions opts;
        opts.setSectionEnabled(SectionKind::eSourceLocation, true);
        return opts;
    }
    static FormatOptions from_sections(std::initializer_list<SectionOptions> sections, std::string separator = std::string {config::k_default_separator})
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
public:
    ~ConsoleSinkOptions() noexcept = default;
    ConsoleSinkOptions() = default;
    ConsoleSinkOptions(const ConsoleSinkOptions &) = default;
    ConsoleSinkOptions(ConsoleSinkOptions &&) noexcept = default;
    ConsoleSinkOptions & operator=(const ConsoleSinkOptions &) = default;
    ConsoleSinkOptions & operator=(ConsoleSinkOptions &&) noexcept = default;
public:
    ConsoleSinkOptions & setTarget(ConsoleTarget target) noexcept { m_target = target; return *this; }
    ConsoleSinkOptions & setColorMode(ColorMode mode) noexcept { m_color_mode = mode; return *this; }
    ConsoleSinkOptions & setTheme(Theme theme)
    {
        m_theme = std::move(theme);
        m_has_custom_theme = true;
        return *this;
    }
    ConsoleSinkOptions & setFormat(FormatOptions format)
    {
        m_format = std::move(format);
        m_has_custom_format = true;
        return *this;
    }
    FormatOptions & format() noexcept
    {
        m_has_custom_format = true;
        return m_format;
    }
    ConsoleSinkOptions & setLevel(Level level) noexcept { m_level = level; return *this; }
    ConsoleSinkOptions & setShowTimestamp(bool show)
    {
        m_format.setSectionEnabled(SectionKind::eTimestamp, show);
        m_has_custom_format = true;
        return *this;
    }
    ConsoleSinkOptions & setShowLoggerName(bool show)
    {
        m_format.setSectionEnabled(SectionKind::eLoggerName, show);
        m_has_custom_format = true;
        return *this;
    }
    ConsoleSinkOptions & setShowLevel(bool show)
    {
        m_format.setSectionEnabled(SectionKind::eLevel, show);
        m_has_custom_format = true;
        return *this;
    }
    ConsoleSinkOptions & setShowSourceLocation(bool show)
    {
        m_format.setSectionEnabled(SectionKind::eSourceLocation, show);
        m_has_custom_format = true;
        return *this;
    }
    ConsoleSinkOptions & setShowThreadId(bool show)
    {
        m_format.setSectionEnabled(SectionKind::eThreadId, show);
        m_has_custom_format = true;
        return *this;
    }
public:
    ConsoleTarget getTarget() const noexcept { return m_target; }
    ColorMode getColorMode() const noexcept { return m_color_mode; }
    const Theme & getTheme() const noexcept { return m_theme; }
    const FormatOptions & getFormat() const noexcept { return m_format; }
    bool hasCustomTheme() const noexcept { return m_has_custom_theme; }
    bool hasCustomFormat() const noexcept { return m_has_custom_format; }
    Level getLevel() const noexcept { return m_level; }
    bool showsTimestamp() const noexcept { return m_format.isSectionEnabled(SectionKind::eTimestamp); }
    bool showsLoggerName() const noexcept { return m_format.isSectionEnabled(SectionKind::eLoggerName); }
    bool showsLevel() const noexcept { return m_format.isSectionEnabled(SectionKind::eLevel); }
    bool showsSourceLocation() const noexcept { return m_format.isSectionEnabled(SectionKind::eSourceLocation); }
    bool showsThreadId() const noexcept { return m_format.isSectionEnabled(SectionKind::eThreadId); }
private:
    ConsoleTarget m_target = ConsoleTarget::eStdout;
    ColorMode m_color_mode = ColorMode::eAuto;
    Theme m_theme = Theme::make_default();
    FormatOptions m_format = FormatOptions::make_default();
    Level m_level = config::k_default_sink_level;
    bool m_has_custom_theme = false;
    bool m_has_custom_format = false;
};

class FileSinkOptions
{
public:
    ~FileSinkOptions() noexcept = default;
    FileSinkOptions() = default;
    explicit FileSinkOptions(std::string path) : m_path(std::move(path)) {}
    FileSinkOptions(const FileSinkOptions &) = default;
    FileSinkOptions(FileSinkOptions &&) noexcept = default;
    FileSinkOptions & operator=(const FileSinkOptions &) = default;
    FileSinkOptions & operator=(FileSinkOptions &&) noexcept = default;
public:
    FileSinkOptions & setPath(std::string path) { m_path = std::move(path); return *this; }
    FileSinkOptions & setLevel(Level level) noexcept { m_level = level; return *this; }
    FileSinkOptions & setTruncate(bool truncate) noexcept { m_truncate = truncate; return *this; }
    FileSinkOptions & setFlushLevel(Level level) noexcept
    {
        m_flush_level = level;
        m_has_custom_flush_level = true;
        return *this;
    }
    FileSinkOptions & setFlushOnWrite(bool flush_on_write) noexcept
    {
        m_flush_level = flush_on_write ? Level::eTrace : Level::eOff;
        m_has_custom_flush_level = true;
        return *this;
    }
    FileSinkOptions & setFormat(FormatOptions format)
    {
        m_format = std::move(format);
        m_has_custom_format = true;
        return *this;
    }
    FormatOptions & format() noexcept
    {
        m_has_custom_format = true;
        return m_format;
    }
    FileSinkOptions & setShowTimestamp(bool show)
    {
        m_format.setSectionEnabled(SectionKind::eTimestamp, show);
        m_has_custom_format = true;
        return *this;
    }
    FileSinkOptions & setShowLoggerName(bool show)
    {
        m_format.setSectionEnabled(SectionKind::eLoggerName, show);
        m_has_custom_format = true;
        return *this;
    }
    FileSinkOptions & setShowLevel(bool show)
    {
        m_format.setSectionEnabled(SectionKind::eLevel, show);
        m_has_custom_format = true;
        return *this;
    }
    FileSinkOptions & setShowSourceLocation(bool show)
    {
        m_format.setSectionEnabled(SectionKind::eSourceLocation, show);
        m_has_custom_format = true;
        return *this;
    }
    FileSinkOptions & setShowThreadId(bool show)
    {
        m_format.setSectionEnabled(SectionKind::eThreadId, show);
        m_has_custom_format = true;
        return *this;
    }
public:
    const std::string & getPath() const noexcept { return m_path; }
    Level getLevel() const noexcept { return m_level; }
    bool isTruncate() const noexcept { return m_truncate; }
    Level getFlushLevel() const noexcept { return m_flush_level; }
    bool hasCustomFlushLevel() const noexcept { return m_has_custom_flush_level; }
    bool flushesOnWrite() const noexcept { return m_flush_level == Level::eTrace; }
    const FormatOptions & getFormat() const noexcept { return m_format; }
    bool hasCustomFormat() const noexcept { return m_has_custom_format; }
    bool showsTimestamp() const noexcept { return m_format.isSectionEnabled(SectionKind::eTimestamp); }
    bool showsLoggerName() const noexcept { return m_format.isSectionEnabled(SectionKind::eLoggerName); }
    bool showsLevel() const noexcept { return m_format.isSectionEnabled(SectionKind::eLevel); }
    bool showsSourceLocation() const noexcept { return m_format.isSectionEnabled(SectionKind::eSourceLocation); }
    bool showsThreadId() const noexcept { return m_format.isSectionEnabled(SectionKind::eThreadId); }
private:
    std::string m_path {};
    Level m_level = config::k_default_sink_level;
    bool m_truncate = false;
    Level m_flush_level = config::k_default_file_flush_level;
    bool m_has_custom_flush_level = false;
    FormatOptions m_format = FormatOptions::make_default_file();
    bool m_has_custom_format = false;
};

class LogOptions
{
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
    LogOptions & setLoggerName(std::string name) { m_logger_name = std::move(name); return *this; }
    LogOptions & setLevel(Level level) noexcept { m_level = level; return *this; }
    LogOptions & setFlushLevel(Level level) noexcept { m_flush_level = level; return *this; }
    LogOptions & setDispatchMode(DispatchMode mode) noexcept { m_dispatch_mode = mode; return *this; }
    LogOptions & setQueueCapacity(std::size_t capacity) noexcept { m_queue_capacity = capacity; return *this; }
    LogOptions & setBatchCapacity(std::size_t capacity) noexcept { m_batch_capacity = capacity; return *this; }
    LogOptions & setMaxMessageBytes(std::size_t bytes) noexcept { m_max_message_bytes = bytes; return *this; }
    LogOptions & setMaxLineBytes(std::size_t bytes) noexcept { m_max_line_bytes = bytes; return *this; }
    LogOptions & setMaxSinkCount(std::size_t count) noexcept { m_max_sink_count = count; return *this; }
    LogOptions & setOverflowPolicy(OverflowPolicy policy) noexcept { m_overflow_policy = policy; return *this; }
    LogOptions & setWakeTarget(AnyWakeableRef wake_target) noexcept { m_wake_target = wake_target; return *this; }
    template <wakeable_c Target>
    requires (not std::same_as<std::remove_cv_t<Target>, AnyWakeableRef>) and (not std::is_const_v<Target>)
    LogOptions & setWakeTarget(Target & wake_target) noexcept
    { return this->setWakeTarget(AnyWakeableRef {wake_target}); }
    // Borrowed PMR resource must outlive Logger (or LogGuard / shutdown() for the global logger).
    LogOptions & setMemoryResource(std::pmr::memory_resource & resource) noexcept
    { m_memory_resource_p = std::addressof(resource); return *this; }
    LogOptions & setTheme(Theme theme) { m_theme = std::move(theme); return *this; }
    LogOptions & setFormat(FormatOptions format) { m_format = std::move(format); return *this; }
    FormatOptions & format()
    {
        if (not m_format.has_value()) { m_format = FormatOptions::make_default(); }
        return *m_format;
    }
    LogOptions & setConsoleOptions(ConsoleSinkOptions options) { m_console_options = std::move(options); return *this; }
    LogOptions & disableConsole() noexcept { m_console_options.reset(); return *this; }
    LogOptions & addFile(FileSinkOptions options) { m_file_options.push_back(std::move(options)); return *this; }
    LogOptions & addSink(AnySink sink)
    {
        if (sink) { m_extra_sinks.push_back(std::move(sink)); }
        return *this;
    }
public:
    LCF_LOG_API StorageRequirements getStorageRequirements() const noexcept;
    const std::string & getLoggerName() const noexcept { return m_logger_name; }
    Level getLevel() const noexcept { return m_level; }
    bool hasFlushLevel() const noexcept { return m_flush_level.has_value(); }
    const std::optional<Level> & getFlushLevel() const noexcept { return m_flush_level; }
    DispatchMode getDispatchMode() const noexcept { return m_dispatch_mode; }
    std::size_t getQueueCapacity() const noexcept { return m_queue_capacity; }
    std::size_t getBatchCapacity() const noexcept { return m_batch_capacity; }
    std::size_t getMaxMessageBytes() const noexcept { return m_max_message_bytes; }
    std::size_t getMaxLineBytes() const noexcept { return m_max_line_bytes; }
    std::size_t getMaxSinkCount() const noexcept { return m_max_sink_count; }
    OverflowPolicy getOverflowPolicy() const noexcept { return m_overflow_policy; }
    AnyWakeableRef getWakeTarget() const noexcept { return m_wake_target; }
    std::pmr::memory_resource & getMemoryResource() const noexcept
    { return m_memory_resource_p ? *m_memory_resource_p : *std::pmr::get_default_resource(); }
    std::pmr::memory_resource * getMemoryResourcePtr() const noexcept { return m_memory_resource_p; }
    bool hasTheme() const noexcept { return m_theme.has_value(); }
    const std::optional<Theme> & getTheme() const noexcept { return m_theme; }
    bool hasFormat() const noexcept { return m_format.has_value(); }
    const std::optional<FormatOptions> & getFormat() const noexcept { return m_format; }
    bool hasConsole() const noexcept { return m_console_options.has_value(); }
    const std::optional<ConsoleSinkOptions> & getConsoleOptions() const noexcept { return m_console_options; }
    std::span<const FileSinkOptions> getFileOptions() const noexcept { return m_file_options; }
    std::span<const AnySink> getExtraSinks() const noexcept { return m_extra_sinks; }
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
