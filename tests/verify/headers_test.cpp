#if !LCF_TEST_USE_MODULES
    #include "library_under_test.h"
#endif

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <memory>
#include <memory_resource>
#include <new>
#include <optional>
#include <ranges>
#include <source_location>
#include <sstream>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

#if defined(_WIN32)
    #ifndef WIN32_LEAN_AND_MEAN
        #define WIN32_LEAN_AND_MEAN
    #endif
    #ifndef NOMINMAX
        #define NOMINMAX
    #endif
    #include <windows.h>
#endif

#if LCF_TEST_USE_MODULES
    #include "library_under_test.h"
#endif

namespace llog = lcf::log;
namespace stdr = std::ranges;
namespace stdv = std::views;

namespace {

template <typename Target, typename... Args>
concept can_query_storage = requires(Args... args) { llog::storage_requirements_of<Target>(args...); };

static_assert(not can_query_storage<llog::Logger> and not can_query_storage<llog::ConsoleSink> and not can_query_storage<llog::FileSink>);
static_assert(not can_query_storage<llog::Logger, std::size_t> and not can_query_storage<llog::ConsoleSink, std::size_t> and not can_query_storage<llog::FileSink, std::size_t>);
static_assert(not can_query_storage<llog::Logger, llog::ConsoleSinkOptions> and not can_query_storage<llog::Logger, llog::FileSinkOptions>);
static_assert(not can_query_storage<llog::ConsoleSink, llog::LogOptions> and not can_query_storage<llog::ConsoleSink, llog::FileSinkOptions>);
static_assert(not can_query_storage<llog::FileSink, llog::LogOptions> and not can_query_storage<llog::FileSink, llog::ConsoleSinkOptions>);
static_assert(not can_query_storage<char, llog::LogOptions> and not can_query_storage<char, llog::ConsoleSinkOptions> and not can_query_storage<char, llog::FileSinkOptions>);
static_assert(llog::storage_requirements_of<char>(1024u).getSizeBytes() == 1024u);
static_assert(llog::storage_requirements_of<llog::Rgb>().getSizeBytes() == sizeof(llog::Rgb));

std::string read_and_remove_file(const std::filesystem::path & path)
{
    std::ifstream ifs {path, std::ios::binary};
    EXPECT_TRUE(ifs.is_open());
    std::ostringstream oss;
    oss << ifs.rdbuf();
    ifs.close();
    std::error_code ec;
    std::filesystem::remove(path, ec);
    return oss.str();
}

class CountingMemoryResource final : public std::pmr::memory_resource
{
public:
    explicit CountingMemoryResource(std::pmr::memory_resource & upstream) noexcept :
        m_upstream_p(&upstream) {}
public:
    void resetCounters() noexcept
    {
        m_alloc_count.store(0, std::memory_order_relaxed);
        m_alloc_bytes.store(0, std::memory_order_relaxed);
    }
    std::size_t getAllocCount() const noexcept { return m_alloc_count.load(std::memory_order_relaxed); }
    std::size_t getAllocBytes() const noexcept { return m_alloc_bytes.load(std::memory_order_relaxed); }
private:
    void * do_allocate(std::size_t bytes, std::size_t alignment) override
    {
        void * block_p = m_upstream_p->allocate(bytes, alignment);
        m_alloc_count.fetch_add(1u, std::memory_order_relaxed);
        m_alloc_bytes.fetch_add(bytes, std::memory_order_relaxed);
        return block_p;
    }
    void do_deallocate(void * block_p, std::size_t bytes, std::size_t alignment) override
    {
        m_upstream_p->deallocate(block_p, bytes, alignment);
    }
    bool do_is_equal(const std::pmr::memory_resource & other) const noexcept override
    {
        return this == &other;
    }
private:
    std::pmr::memory_resource * m_upstream_p = nullptr;
    std::atomic<std::size_t> m_alloc_count {0};
    std::atomic<std::size_t> m_alloc_bytes {0};
};

} // namespace

TEST(PublicApi, Version)
{
    EXPECT_EQ(llog::version(), 1);
}

TEST(Error, CustomErrorCategoryAndCodes)
{
    const auto ok_ec = llog::make_error_code(llog::errc::ok);
    EXPECT_FALSE(static_cast<bool>(ok_ec));
    EXPECT_EQ(ok_ec.message(), "success");

    const auto ec = llog::make_error_code(llog::errc::invalid_queue_capacity);
    EXPECT_TRUE(static_cast<bool>(ec));
    EXPECT_EQ(ec, llog::errc::invalid_queue_capacity);
    EXPECT_EQ(&ec.category(), &llog::log_category());
    EXPECT_STREQ(ec.category().name(), "lcf.log");
    EXPECT_FALSE(ec.message().empty());

    const auto empty_path_ec = llog::make_error_code(llog::errc::empty_file_path);
    EXPECT_EQ(empty_path_ec, llog::errc::empty_file_path);
    EXPECT_NE(ec, empty_path_ec);
}

TEST(Presets, SamplePaletteAndWrap)
{
    const auto & violet_cyan_palette = llog::presets::k_violet_cyan;
    ASSERT_EQ(violet_cyan_palette.size(), 3u);
    EXPECT_EQ(llog::sample_palette(violet_cyan_palette, 0.0), llog::rgb(0x9566FF));
    EXPECT_EQ(llog::sample_palette(violet_cyan_palette, 0.5), llog::rgb(0x478FFF));
    EXPECT_EQ(llog::sample_palette(violet_cyan_palette, 1.0), llog::rgb(0x03EDF9));

    EXPECT_EQ(llog::sample_palette(violet_cyan_palette, 0.0, true), llog::rgb(0x9566FF));
    EXPECT_EQ(llog::sample_palette(violet_cyan_palette, 0.5, true), llog::rgb(0x03EDF9));

    const auto & prism_rainbow_palette = llog::presets::k_prism_rainbow;
    ASSERT_EQ(prism_rainbow_palette.size(), 9u);
    EXPECT_EQ(prism_rainbow_palette.front(), prism_rainbow_palette.back());
    EXPECT_EQ(llog::sample_palette(prism_rainbow_palette, 0.0, true), prism_rainbow_palette.front());
    EXPECT_EQ(llog::sample_palette(prism_rainbow_palette, 1.0, true), prism_rainbow_palette.front());
}

TEST(Structs, AccessorsAggregatesStructuredBindingsAndConstexprTables)
{
    static_assert(std::is_aggregate_v<llog::Rgb>);
    static_assert(std::is_aggregate_v<llog::StorageRequirements>);
    static_assert(std::is_aggregate_v<llog::Record>);

    static_assert(llog::level_name(llog::Level::eTrace) == "TRACE");
    static_assert(llog::level_name(llog::Level::eCritical) == "CRIT");
    static_assert(llog::level_short_name(llog::Level::eWarn) == "WRN");
    static_assert(llog::SectionOptions::default_format_for(llog::SectionKind::eLevel) == "[{:5}]");
    static_assert(llog::LogOptions::k_default_queue_capacity == llog::config::k_default_queue_capacity);
    static_assert(llog::LogOptions::k_default_batch_capacity == llog::config::k_default_batch_capacity);
    static_assert(llog::LogOptions::k_default_max_message_bytes == llog::config::k_default_max_message_bytes);
    static_assert(llog::LogOptions::k_default_max_line_bytes == llog::config::k_default_max_line_bytes);
    static_assert(llog::ColorStyle::k_max_stops == llog::config::k_max_color_stops);

    constexpr llog::Rgb color = llog::rgb(0x3EB498);
    static_assert(color.getR() == 0x3Eu and color.getG() == 0xB4u and color.getB() == 0x98u);
    static_assert(color.toHex() == 0x3EB498u);
    const auto [r, g, b] = color;
    EXPECT_EQ(r, 0x3Eu);
    EXPECT_EQ(g, 0xB4u);
    EXPECT_EQ(b, 0x98u);

    constexpr llog::ColorStyle hex_style {0x3EB498};
    static_assert(hex_style.hasCustomStops() and hex_style.getStopCount() == 1u);
    static_assert(hex_style.getStyle() == llog::TextStyle::eDefault);
    EXPECT_EQ(hex_style.getStops().size(), 1u);
    EXPECT_EQ(hex_style.getStops().front(), color);

    constexpr llog::StorageRequirements requirements = llog::storage_requirements_of<std::uint64_t>(4u);
    static_assert(not requirements.isEmpty());
    static_assert(requirements.getSizeBytes() == sizeof(std::uint64_t) * 4u and requirements.getAlignment() == alignof(std::uint64_t));
    const auto [bytes, align] = requirements;
    EXPECT_EQ(bytes, requirements.getSizeBytes());
    EXPECT_EQ(align, requirements.getAlignment());

    const llog::Record record {
        .m_timestamp = llog::Record::clock_t::now(),
        .m_level = llog::Level::eWarn,
        .m_logger_name = "core",
        .m_message = "payload",
        .m_location = std::source_location::current(),
        .m_thread_id = 12u,
        .m_style = llog::TextStyle::eAccent,
    };
    const auto [timestamp, level, logger_name, message, location, thread_id, style, custom_palette] = record;
    EXPECT_EQ(record.getTimestamp(), timestamp);
    EXPECT_EQ(record.getLevel(), level);
    EXPECT_EQ(record.getLoggerName(), logger_name);
    EXPECT_EQ(record.getMessage(), message);
    EXPECT_EQ(record.getLocation().line(), location.line());
    EXPECT_EQ(record.getThreadId(), thread_id);
    EXPECT_EQ(record.getStyle(), style);
    EXPECT_TRUE(record.getCustomPalette().empty() and custom_palette.empty());

    EXPECT_EQ(llog::SectionOptions::message().getColor(), std::nullopt);
    EXPECT_EQ(llog::SectionOptions::message().setColor(color).getColor(), color);

    const llog::Logger empty_logger {};
    EXPECT_FALSE(static_cast<bool>(empty_logger));
}

TEST(Color, ApplyGradientPreservesUtf8Codepoints)
{
    const std::string input = "Hi 彩虹 🌈!";
    const std::string styled = llog::apply_gradient_ansi(input, llog::presets::k_prism_rainbow);

    EXPECT_NE(styled.find("\x1b[38;2;"), std::string::npos);
    EXPECT_NE(styled.find("\x1b[0m"), std::string::npos);
    EXPECT_NE(styled.find("彩"), std::string::npos);
    EXPECT_NE(styled.find("虹"), std::string::npos);
    EXPECT_NE(styled.find("🌈"), std::string::npos);
}

TEST(Format, DefaultOrderPlacesSourceLocationAtEndWithDistinctColors)
{
    llog::Record record {
        .m_timestamp = llog::Record::clock_t::now(),
        .m_level = llog::Level::eInfo,
        .m_logger_name = "demo_app",
        .m_message = "hello world",
        .m_location = std::source_location::current(),
        .m_thread_id = 42u,
    };

    auto format_options = llog::FormatOptions::make_default();
    format_options.setSectionEnabled(llog::SectionKind::eSourceLocation, true);

    const std::string plain = llog::format_record_plain(record, format_options);
    const std::size_t name_pos = plain.find("[demo_app]");
    const std::size_t level_pos = plain.find("[INFO ]");
    const std::size_t message_pos = plain.find("hello world");
    const std::size_t location_pos = plain.find("(headers_test.cpp:");

    ASSERT_NE(name_pos, std::string::npos);
    ASSERT_NE(level_pos, std::string::npos);
    ASSERT_NE(message_pos, std::string::npos);
    ASSERT_NE(location_pos, std::string::npos);
    EXPECT_LT(name_pos, level_pos);
    EXPECT_LT(level_pos, message_pos);
    EXPECT_LT(message_pos, location_pos);

    const auto theme = llog::presets::make_neon_prism_theme();
    const std::string ansi = llog::format_record_ansi(record, format_options, theme);
    EXPECT_NE(ansi.find("\x1b[38;2;84;135;126m"), std::string::npos);
    EXPECT_NE(ansi.find("\x1b[38;2;78;196;207m"), std::string::npos);
    EXPECT_NE(ansi.find("\x1b[38;2;154;134;184m"), std::string::npos);
    EXPECT_LT(ansi.find("hello world"), ansi.find("headers_test.cpp"));
}

TEST(Format, OptionalSectionsCanAllBeDisabledWhileMessageRemainsMandatory)
{
    llog::Record record {
        .m_timestamp = llog::Record::clock_t::now(),
        .m_level = llog::Level::eError,
        .m_logger_name = "app",
        .m_message = "only payload",
        .m_location = std::source_location::current(),
        .m_thread_id = 99u,
    };

    auto message_section = llog::SectionOptions::message();
    EXPECT_TRUE(message_section.isRequired());
    EXPECT_FALSE(message_section.isOptional());
    message_section.setEnabled(false);
    EXPECT_TRUE(message_section.isEnabled());

    llog::FormatOptions only_message_format;
    only_message_format
        .setSectionEnabled(llog::SectionKind::eTimestamp, false)
        .setSectionEnabled(llog::SectionKind::eThreadId, false)
        .setSectionEnabled(llog::SectionKind::eLoggerName, false)
        .setSectionEnabled(llog::SectionKind::eLevel, false)
        .setSectionEnabled(llog::SectionKind::eSourceLocation, false)
        .setSectionEnabled(llog::SectionKind::eMessage, false);
    EXPECT_TRUE(only_message_format.isSectionEnabled(llog::SectionKind::eMessage));
    EXPECT_EQ(llog::format_record_plain(record, only_message_format), "only payload\n");

    auto missing_message_format = llog::FormatOptions::from_sections({llog::SectionOptions::level("[{1}]")});
    EXPECT_EQ(llog::format_record_plain(record, missing_message_format), "[ERR] only payload\n");

    missing_message_format.setSectionOrder({llog::SectionKind::eLoggerName});
    EXPECT_EQ(llog::format_record_plain(record, missing_message_format), "[app] only payload\n");

    missing_message_format.clearSections();
    EXPECT_EQ(llog::format_record_plain(record, missing_message_format), "only payload\n");
}

TEST(Format, CustomSectionOrderFormatColorsAndInvalidFormatFallback)
{
    llog::Record record {
        .m_timestamp = llog::Record::clock_t::now(),
        .m_level = llog::Level::eWarn,
        .m_logger_name = "net",
        .m_message = "packet delayed",
        .m_location = std::source_location::current(),
        .m_thread_id = 7u,
    };

    auto format_options = llog::FormatOptions::from_sections({
        llog::SectionOptions::level("<{1}>"),
        llog::SectionOptions::thread_id("T{:03}").setColor(llog::rgb(0x112233)),
        llog::SectionOptions::logger_name("{{{}}}").setPalette(llog::presets::k_rose_ice),
        llog::SectionOptions::literal("|").setColor(llog::rgb(0x445566)),
        llog::SectionOptions::message().setColorMode(llog::SectionColorMode::eLevelPalette),
        llog::SectionOptions::source_location("@{}:{}").setColor(llog::rgb(0x778899)),
    });

    const std::string plain = llog::format_record_plain(record, format_options);
    EXPECT_EQ(plain.find("<WRN> T007 {net} | packet delayed @headers_test.cpp:"), 0u);

    const std::string ansi = llog::format_record_ansi(record, format_options, llog::presets::make_neon_prism_theme());
    EXPECT_NE(ansi.find("\x1b[38;2;17;34;51mT007\x1b[0m"), std::string::npos);
    EXPECT_NE(ansi.find("\x1b[38;2;68;85;102m|\x1b[0m"), std::string::npos);
    EXPECT_NE(ansi.find("\x1b[38;2;119;136;153m@headers_test.cpp:"), std::string::npos);

    format_options.setSectionOrder({
        llog::SectionKind::eSourceLocation,
        llog::SectionKind::eLevel,
        llog::SectionKind::eMessage,
    });
    const std::string reordered = llog::format_record_plain(record, format_options);
    EXPECT_EQ(reordered.find("@headers_test.cpp:"), 0u);
    EXPECT_LT(reordered.find("<WRN>"), reordered.find("packet delayed"));

    format_options.setSectionFormat(llog::SectionKind::eLevel, "{unclosed");
    const std::string safe = llog::format_record_plain(record, format_options);
    EXPECT_NE(safe.find("[WARN ]"), std::string::npos);
}

TEST(CompileLevel, CompiledOutLevelsAreNoOps)
{
#if defined(NDEBUG) && !defined(LCF_LOG_ACTIVE_LEVEL_TEST_OVERRIDE)
    EXPECT_EQ(llog::k_compiled_min_level, llog::Level::eInfo);
    EXPECT_FALSE(llog::is_compiled_level(llog::Level::eTrace));
    EXPECT_FALSE(llog::is_compiled_level(llog::Level::eDebug));
    EXPECT_TRUE(llog::is_compiled_level(llog::Level::eInfo));
#endif

    std::vector<llog::Level> captured_levels;
    auto sink = llog::make_callback_sink([&](const llog::Record & record) {
        captured_levels.push_back(record.m_level);
    });

    llog::LogOptions options;
    options.setLoggerName("compile_lvl")
        .setLevel(llog::Level::eTrace)
        .disableConsole()
        .addSink(sink);

    auto expected_logger = llog::make_logger(options);
    ASSERT_TRUE(expected_logger.has_value());
    auto logger = std::move(*expected_logger);
    EXPECT_TRUE(static_cast<bool>(logger));

    logger.trace("trace {}", 1);
    logger.debug("debug {}", 2);
    logger.info("info {}", 3);
    logger.warn("warn {}", 4);

    std::vector<llog::Level> expected_levels;
    if constexpr (llog::is_compiled_level(llog::Level::eTrace)) { expected_levels.push_back(llog::Level::eTrace); }
    if constexpr (llog::is_compiled_level(llog::Level::eDebug)) { expected_levels.push_back(llog::Level::eDebug); }
    if constexpr (llog::is_compiled_level(llog::Level::eInfo)) { expected_levels.push_back(llog::Level::eInfo); }
    if constexpr (llog::is_compiled_level(llog::Level::eWarn)) { expected_levels.push_back(llog::Level::eWarn); }
    EXPECT_EQ(captured_levels, expected_levels);
}

TEST(Memory, FixedPmrResourceZeroAllocationsOnSteadyStateAndOomHandling)
{
    const auto tmp_path = std::filesystem::temp_directory_path() / "lcf_log_verify_pmr.log";
    std::error_code ec;
    std::filesystem::remove(tmp_path, ec);

    {
        std::array<std::byte, 32> tiny_buffer {};
        std::pmr::monotonic_buffer_resource tiny_pool {
            tiny_buffer.data(), tiny_buffer.size(), std::pmr::null_memory_resource()};
        llog::LogOptions tiny_options;
        tiny_options.setLoggerName("tiny")
            .setDispatchMode(llog::DispatchMode::eQueued)
            .setQueueCapacity(16u)
            .setMemoryResource(tiny_pool)
            .disableConsole();
        auto expected_tiny_logger = llog::make_logger(tiny_options);
        ASSERT_FALSE(expected_tiny_logger.has_value());
        EXPECT_EQ(expected_tiny_logger.error(), llog::errc::out_of_memory);
    }

    llog::LogOptions options;
    options.setLoggerName("pmr_queued")
        .setLevel(llog::Level::eInfo)
        .setDispatchMode(llog::DispatchMode::eQueued)
        .setQueueCapacity(32u)
        .setBatchCapacity(8u)
        .setMaxMessageBytes(128u)
        .setMaxLineBytes(512u)
        .setTheme(llog::presets::make_neon_prism_theme().setRainbowQuotedStrings(true))
        .disableConsole()
        .addFile(llog::FileSinkOptions {tmp_path.string()}
            .setTruncate(true)
            .setFlushOnWrite(false));

    const llog::StorageRequirements requirements = llog::storage_requirements_of<llog::Logger>(options);
    ASSERT_GT(requirements.getSizeBytes(), 0u);

    std::vector<std::byte> storage(requirements.getSizeBytes() + requirements.getAlignment());
    std::pmr::monotonic_buffer_resource pool {
        storage.data(), storage.size(), std::pmr::null_memory_resource()};
    CountingMemoryResource counting_resource {pool};
    options.setMemoryResource(counting_resource);

    {
        auto expected_logger = llog::make_logger(options);
        ASSERT_TRUE(expected_logger.has_value()) << expected_logger.error().message();
        auto logger = std::move(*expected_logger);
        EXPECT_GT(counting_resource.getAllocCount(), 0u);

        counting_resource.resetCounters();
        stdr::for_each(stdv::iota(0, 20), [&](int message_index) {
            logger.info<llog::rainbow>("固定资源日志 #{} \"quoted\" UTF-8 彩虹", message_index);
        });
        const std::string long_message(300u, 'A');
        logger.warn("overflow: {}", long_message);

        EXPECT_EQ(logger.dispatchQueued(8u), 8u);

        logger.requestStop();
        EXPECT_EQ(logger.drainQueued(), 13u);
        EXPECT_TRUE(logger.isStopped());

        EXPECT_EQ(counting_resource.getAllocCount(), 0u);
        EXPECT_EQ(counting_resource.getAllocBytes(), 0u);
    }

    const std::string content = read_and_remove_file(tmp_path);
    EXPECT_NE(content.find("固定资源日志 #0 \"quoted\" UTF-8 彩虹"), std::string::npos);
    EXPECT_NE(content.find("固定资源日志 #19 \"quoted\" UTF-8 彩虹"), std::string::npos);
    EXPECT_NE(content.find("overflow: AAAA"), std::string::npos);
}

TEST(Logger, NttpStylesLevelFilteringAndSourceLocation)
{
    struct Captured
    {
        llog::Level m_level;
        std::string m_logger_name;
        std::string m_message;
        std::string m_file;
        std::uint_least32_t m_line;
        llog::TextStyle m_style;
        std::size_t m_custom_stop_count;
        llog::Rgb m_first_custom_stop;
    };

    std::vector<Captured> records;
    auto sink = llog::make_callback_sink([&](const llog::Record & record) {
        llog::Rgb first_custom_stop {};
        if (not record.m_custom_palette.empty()) { first_custom_stop = record.m_custom_palette.front(); }
        records.push_back(Captured {
            .m_level = record.m_level,
            .m_logger_name = std::string {record.m_logger_name},
            .m_message = std::string {record.m_message},
            .m_file = record.m_location.file_name(),
            .m_line = record.m_location.line(),
            .m_style = record.m_style,
            .m_custom_stop_count = record.m_custom_palette.size(),
            .m_first_custom_stop = first_custom_stop,
        });
    });

    llog::LogOptions options;
    options.setLoggerName("engine")
        .setLevel(llog::Level::eInfo)
        .disableConsole()
        .addSink(sink);

    auto expected_logger = llog::make_logger(options);
    ASSERT_TRUE(expected_logger.has_value());
    auto logger = std::move(*expected_logger);

    logger.trace("ignored {}", 1);
    logger.debug<llog::rainbow>("ignored {}", 2);
    const auto expected_line = __LINE__ + 1;
    logger.info("hello {} #{}", "world", 42);
    logger.warn<llog::rainbow>("rainbow {}", "文本");
    logger.info<llog::accent>("accent {}", 7);
    logger.error<llog::presets::k_rose_ice>("preset stops");
    logger.critical<llog::rgb(0x72E3B2)>("single rgb");
    logger.info<llog::green>("named green");
    logger.info<0x3eb498>("hex int literal");

    ASSERT_EQ(records.size(), 7u);
    EXPECT_EQ(records[0].m_level, llog::Level::eInfo);
    EXPECT_EQ(records[0].m_logger_name, "engine");
    EXPECT_EQ(records[0].m_message, "hello world #42");
    EXPECT_EQ(records[0].m_line, static_cast<std::uint_least32_t>(expected_line));
    EXPECT_NE(records[0].m_file.find("headers_test.cpp"), std::string::npos);
    EXPECT_EQ(records[0].m_style, llog::TextStyle::eDefault);

    EXPECT_EQ(records[1].m_level, llog::Level::eWarn);
    EXPECT_EQ(records[1].m_message, "rainbow 文本");
    EXPECT_EQ(records[1].m_style, llog::TextStyle::eRainbow);
    EXPECT_EQ(records[1].m_message.find('\x1b'), std::string::npos);

    EXPECT_EQ(records[2].m_style, llog::TextStyle::eAccent);

    EXPECT_EQ(records[3].m_custom_stop_count, llog::presets::k_rose_ice.size());
    EXPECT_EQ(records[3].m_first_custom_stop, llog::presets::k_rose_ice.front());

    EXPECT_EQ(records[4].m_custom_stop_count, 1u);
    EXPECT_EQ(records[4].m_first_custom_stop, llog::rgb(0x72E3B2));

    EXPECT_EQ(records[5].m_custom_stop_count, 1u);
    EXPECT_EQ(records[5].m_first_custom_stop, llog::colors::green);

    EXPECT_EQ(records[6].m_custom_stop_count, 1u);
    EXPECT_EQ(records[6].m_first_custom_stop, (llog::Rgb {0x3E, 0xB4, 0x98}));

    static_assert(llog::rgb(0x3eb498) == llog::Rgb {62u, 180u, 152u});
    const std::array<llog::Rgb, 1> single_mint {llog::rgb(0x3eb498)};
    llog::Record ansi_record {
        .m_level = llog::Level::eInfo,
        .m_message = "mint text",
        .m_custom_palette = single_mint,
    };
    const std::string ansi_line = llog::format_record_ansi(ansi_record);
    EXPECT_NE(ansi_line.find("\x1b[38;2;62;180;152mmint text\x1b[0m"), std::string::npos);
}

TEST(Logger, QueuedDispatchWakeableDrainAndOverflow)
{
    struct CountingWakeable
    {
        void wake() noexcept { m_wakes.fetch_add(1, std::memory_order_relaxed); }

        std::atomic<int> m_wakes {0};
    };

    CountingWakeable wakeable;
    llog::AnyWakeableRef wake_ref = wakeable;
    EXPECT_TRUE(static_cast<bool>(wake_ref));
    EXPECT_EQ(wake_ref, llog::AnyWakeableRef {wakeable});
    EXPECT_FALSE(static_cast<bool>(llog::AnyWakeableRef {nullptr}));
    wake_ref.reset();
    EXPECT_FALSE(static_cast<bool>(wake_ref));

    std::vector<std::string> delivered_messages;
    auto sink = llog::make_callback_sink([&](const llog::Record & record) {
        delivered_messages.emplace_back(record.m_message);
    });

    llog::LogOptions options;
    options.setLoggerName("queued")
        .setLevel(llog::Level::eTrace)
        .setDispatchMode(llog::DispatchMode::eQueued)
        .setQueueCapacity(2u)
        .setOverflowPolicy(llog::OverflowPolicy::eDropOldest)
        .setWakeTarget(wakeable)
        .disableConsole()
        .addSink(sink);

    auto expected_logger = llog::make_logger(options);
    ASSERT_TRUE(expected_logger.has_value());
    auto logger = std::move(*expected_logger);

    EXPECT_FALSE(logger.hasPending());
    EXPECT_EQ(logger.dispatchQueued(1u), 0u);

    logger.info("msg-1");
    logger.info<llog::rainbow>("msg-2");
    logger.info<llog::presets::k_violet_cyan>("msg-3");

    EXPECT_TRUE(delivered_messages.empty());
    EXPECT_TRUE(logger.hasPending());
    EXPECT_EQ(logger.getPendingCount(), 2u);
    EXPECT_EQ(logger.getDroppedCount(), 1u);
    EXPECT_EQ(wakeable.m_wakes.load(), 3);

    EXPECT_EQ(logger.dispatchQueued(1u), 1u);
    ASSERT_EQ(delivered_messages.size(), 1u);
    EXPECT_EQ(delivered_messages[0], "msg-2");

    logger.setWakeTarget(nullptr);
    logger.requestStop();
    EXPECT_EQ(wakeable.m_wakes.load(), 3);
    EXPECT_FALSE(logger.isStopped());

    EXPECT_EQ(logger.drainQueued(), 1u);
    EXPECT_FALSE(logger.hasPending());
    EXPECT_TRUE(logger.isStopped());
    ASSERT_EQ(delivered_messages.size(), 2u);
    EXPECT_EQ(delivered_messages[1], "msg-3");
}

TEST(Module, ConfigureAppliesGloballyAndRejectsInvalidOptions)
{
    llog::LogOptions invalid_options;
    invalid_options.setDispatchMode(llog::DispatchMode::eQueued).setQueueCapacity(0u).disableConsole();
    auto expected_bad_guard = llog::configure(std::move(invalid_options));
    ASSERT_FALSE(expected_bad_guard.has_value());
    EXPECT_EQ(expected_bad_guard.error(), llog::errc::invalid_queue_capacity);

    std::vector<std::string> messages;
    auto sink = llog::make_callback_sink([&](const llog::Record & record) {
        messages.emplace_back(record.m_message);
    });

    {
        llog::LogOptions valid_options;
        valid_options.setLoggerName("global_app")
            .setLevel(llog::Level::eWarn)
            .disableConsole()
            .addSink(sink);
        auto expected_guard = llog::configure(std::move(valid_options));
        ASSERT_TRUE(expected_guard.has_value()) << expected_guard.error().message();
        EXPECT_TRUE(static_cast<bool>(*expected_guard));
        EXPECT_TRUE(llog::is_configured());

        llog::info("filtered out");
        llog::warn<llog::rainbow>("kept {}", 1);
        EXPECT_EQ(messages.size(), 1u);
        EXPECT_EQ(messages[0], "kept 1");
    }
    EXPECT_FALSE(llog::is_configured());
}

TEST(Module, LogGuardMoveResetReleaseAndGenerationIsolation)
{
    llog::LogGuard empty_guard {};
    EXPECT_FALSE(static_cast<bool>(empty_guard));

    // Move transfer + explicit reset
    {
        auto expected_first_guard = llog::configure(llog::LogOptions {}.setLoggerName("g1").disableConsole());
        ASSERT_TRUE(expected_first_guard.has_value());
        llog::LogGuard moved_guard = std::move(*expected_first_guard);
        EXPECT_FALSE(static_cast<bool>(*expected_first_guard));
        EXPECT_TRUE(static_cast<bool>(moved_guard));
        EXPECT_TRUE(llog::is_configured());

        moved_guard.reset();
        EXPECT_FALSE(static_cast<bool>(moved_guard));
        EXPECT_FALSE(llog::is_configured());
    }

    // Reconfigure supersedes older guard: old guard destruction must NOT shut down newer logger
    {
        auto expected_old_guard = llog::configure(llog::LogOptions {}.setLoggerName("old").disableConsole());
        ASSERT_TRUE(expected_old_guard.has_value());
        auto old_guard = std::move(*expected_old_guard);

        auto expected_new_guard = llog::configure(llog::LogOptions {}.setLoggerName("new").disableConsole());
        ASSERT_TRUE(expected_new_guard.has_value());
        auto new_guard = std::move(*expected_new_guard);

        old_guard.reset();
        EXPECT_TRUE(llog::is_configured());
        EXPECT_EQ(llog::default_logger().getName(), "new");

        new_guard.reset();
        EXPECT_FALSE(llog::is_configured());
    }

    // Release disarms automatic scope-exit shutdown until explicit shutdown()
    {
        auto expected_released_guard = llog::configure(llog::LogOptions {}.setLoggerName("released").disableConsole());
        ASSERT_TRUE(expected_released_guard.has_value());
        expected_released_guard->release();
        EXPECT_FALSE(static_cast<bool>(*expected_released_guard));
    }
    EXPECT_TRUE(llog::is_configured());
    llog::shutdown();
    EXPECT_FALSE(llog::is_configured());
}

TEST(Sink, FileSinkWritesPlainTextWithoutAnsiAndHonorsCustomFormat)
{
    auto expected_empty_sink = llog::make_file_sink(llog::FileSinkOptions {});
    ASSERT_FALSE(expected_empty_sink.has_value());
    EXPECT_EQ(expected_empty_sink.error(), llog::errc::empty_file_path);

    const auto tmp_path = std::filesystem::temp_directory_path() / "lcf_log_verify_plain.log";
    std::error_code ec;
    std::filesystem::remove(tmp_path, ec);

    auto custom_format = llog::FormatOptions::from_sections({
        llog::SectionOptions::level("[{1}]"),
        llog::SectionOptions::logger_name("<{}>"),
        llog::SectionOptions::message(),
        llog::SectionOptions::source_location("@{}:{}"),
    });

    llog::LogOptions options;
    options.setLoggerName("file_test")
        .setLevel(llog::Level::eTrace)
        .setFormat(std::move(custom_format))
        .disableConsole()
        .addFile(llog::FileSinkOptions {tmp_path.string()}
            .setTruncate(true)
            .setFlushOnWrite(true));

    auto expected_logger = llog::make_logger(options);
    ASSERT_TRUE(expected_logger.has_value()) << expected_logger.error().message();
    auto logger = std::move(*expected_logger);
    ASSERT_EQ(logger.getFileSinkCount(), 1u);
    auto file_sink = logger.getFileSink(0u);
    ASSERT_TRUE(static_cast<bool>(file_sink));
    EXPECT_EQ(file_sink.getPath(), tmp_path.string());
    EXPECT_TRUE(file_sink.isFlushingOnWrite());

    logger.info<llog::rainbow>("彩虹日志 \"quoted\" {}", 123);
    logger.error("plain error {}", "boom");
    logger.flush();

    const std::string content = read_and_remove_file(tmp_path);
    EXPECT_EQ(content.find('\x1b'), std::string::npos);
    const std::size_t line1 = content.find("[INF] <file_test> 彩虹日志 \"quoted\" 123 @headers_test.cpp:");
    const std::size_t line2 = content.find("[ERR] <file_test> plain error boom @headers_test.cpp:");
    EXPECT_NE(line1, std::string::npos);
    EXPECT_NE(line2, std::string::npos);
}

TEST(Sink, ConsoleSinkThemeFormatAndColorMode)
{
    auto console_sink = llog::make_console_sink(llog::ConsoleSinkOptions {}.setColorMode(llog::ColorMode::eNever));
    ASSERT_TRUE(static_cast<bool>(console_sink));
    EXPECT_EQ(console_sink.getColorMode(), llog::ColorMode::eNever);
    EXPECT_FALSE(console_sink.isColorEnabled());

    console_sink.setColorMode(llog::ColorMode::eAlways);
    EXPECT_EQ(console_sink.getColorMode(), llog::ColorMode::eAlways);
    EXPECT_TRUE(console_sink.isColorEnabled());

    auto custom_theme = llog::presets::make_neon_prism_theme();
    custom_theme.setRainbowQuotedStrings(true);
    console_sink.setTheme(custom_theme);
    EXPECT_TRUE(console_sink.getTheme().isUsingDefaultTextColor());
    EXPECT_TRUE(console_sink.getTheme().hasRainbowQuotedStrings());

    llog::ConsoleSinkOptions console_options {};
    EXPECT_FALSE(console_options.isSectionEnabled(llog::SectionKind::eSourceLocation));
    console_options.setSectionEnabled(llog::SectionKind::eSourceLocation, true);
    EXPECT_TRUE(console_options.isSectionEnabled(llog::SectionKind::eSourceLocation));

    auto format_options = llog::FormatOptions::make_default();
    format_options.setSectionFormat(llog::SectionKind::eSourceLocation, "@{}:{}");
    console_sink.setFormat(format_options);
    const auto saved_format = console_sink.getFormat();
    const llog::SectionOptions * location_section_p = saved_format.findSection(llog::SectionKind::eSourceLocation);
    ASSERT_NE(location_section_p, nullptr);
    EXPECT_EQ(location_section_p->getFormat(), "@{}:{}");
}

TEST(Sink, CustomNonInheritedSinkViaAnySink)
{
    struct PlainSink
    {
        void write(const llog::Record & record) { m_messages_p->emplace_back(record.m_message); }
        void flush() { ++(*m_flushes_p); }

        std::vector<std::string> * m_messages_p;
        int * m_flushes_p;
    };

    struct FilteringSink
    {
        bool shouldLog(llog::Level level) const noexcept { return level >= llog::Level::eError; }
        void write(const llog::Record & record) { m_messages_p->emplace_back(record.m_message); }
        void flush() {}

        std::vector<std::string> * m_messages_p;
    };

    static_assert(llog::sink_c<PlainSink>);
    static_assert(llog::sink_c<FilteringSink>);

    std::vector<std::string> plain_messages;
    std::vector<std::string> filtered_messages;
    int flushes = 0;

    llog::LogOptions options;
    options.setLoggerName("custom_sink")
        .setLevel(llog::Level::eTrace)
        .disableConsole()
        .addSink(PlainSink {&plain_messages, &flushes})
        .addSink(std::make_shared<FilteringSink>(FilteringSink {&filtered_messages}));

    auto expected_logger = llog::make_logger(options);
    ASSERT_TRUE(expected_logger.has_value());
    auto logger = std::move(*expected_logger);

    logger.info("info-msg");
    logger.error("error-msg");
    logger.flush();

    ASSERT_EQ(plain_messages.size(), 2u);
    EXPECT_EQ(plain_messages[0], "info-msg");
    EXPECT_EQ(plain_messages[1], "error-msg");
    EXPECT_GE(flushes, 1);

    ASSERT_EQ(filtered_messages.size(), 1u);
    EXPECT_EQ(filtered_messages[0], "error-msg");
}

TEST(Sink, FileSinkAutoFlushLevelAndLoggerCascade)
{
    const auto tmp_path = std::filesystem::temp_directory_path() / "lcf_log_verify_auto_flush.log";
    std::error_code ec;
    std::filesystem::remove(tmp_path, ec);

    const llog::FileSinkOptions default_file_options {tmp_path.string()};
    EXPECT_EQ(default_file_options.getFlushLevel(), llog::config::k_default_file_flush_level);
    EXPECT_EQ(default_file_options.getFlushLevel(), llog::Level::eError);
    EXPECT_FALSE(default_file_options.isFlushingOnWrite());
    EXPECT_FALSE(default_file_options.isTruncating());
    EXPECT_TRUE(default_file_options.isSectionEnabled(llog::SectionKind::eSourceLocation));

    {
        llog::LogOptions log_options;
        log_options.setLoggerName("auto_flush")
            .setLevel(llog::Level::eTrace)
            .disableConsole()
            .addFile(llog::FileSinkOptions {tmp_path.string()}.setTruncate(true));

        auto expected_logger = llog::make_logger(log_options);
        ASSERT_TRUE(expected_logger.has_value()) << expected_logger.error().message();
        auto logger = std::move(*expected_logger);
        ASSERT_EQ(logger.getFileSinkCount(), 1u);
        EXPECT_EQ(logger.getFileSink(0).getFlushLevel(), llog::Level::eError);

        // No explicit logger.flush() call: eError triggers automatic flush immediately.
        logger.info("buffered-info");
        logger.error("auto-flushed-error");

        std::ifstream ifs {tmp_path, std::ios::binary};
        ASSERT_TRUE(ifs.is_open());
        std::ostringstream oss;
        oss << ifs.rdbuf();
        const std::string live_content = oss.str();
        EXPECT_NE(live_content.find("buffered-info"), std::string::npos);
        EXPECT_NE(live_content.find("auto-flushed-error"), std::string::npos);
    }
    std::filesystem::remove(tmp_path, ec);

    struct CountingFlushSink
    {
        void write(const llog::Record &) {}
        void flush() { ++(*m_flushes_p); }

        int * m_flushes_p = nullptr;
    };

    int custom_flushes = 0;
    {
        llog::LogOptions cascade_options;
        cascade_options.setLoggerName("cascade_flush")
            .setLevel(llog::Level::eTrace)
            .setFlushLevel(llog::Level::eWarn)
            .disableConsole()
            .addFile(llog::FileSinkOptions {tmp_path.string()}.setTruncate(true))
            .addSink(CountingFlushSink {&custom_flushes});

        auto expected_logger = llog::make_logger(cascade_options);
        ASSERT_TRUE(expected_logger.has_value()) << expected_logger.error().message();
        auto logger = std::move(*expected_logger);
        EXPECT_EQ(logger.getFlushLevel(), llog::Level::eWarn);
        EXPECT_EQ(logger.getFileSink(0).getFlushLevel(), llog::Level::eWarn);

        logger.info("info-no-flush");
        EXPECT_EQ(custom_flushes, 0);
        logger.warn("warn-auto-flush");
        EXPECT_EQ(custom_flushes, 1);

        logger.setFlushLevel(llog::Level::eOff);
        EXPECT_EQ(logger.getFlushLevel(), llog::Level::eOff);
        EXPECT_EQ(logger.getFileSink(0).getFlushLevel(), llog::Level::eOff);
        logger.error("error-no-flush-when-off");
        EXPECT_EQ(custom_flushes, 1);
    }
    std::filesystem::remove(tmp_path, ec);
}

#if defined(_WIN32)
TEST(Sink, ConsoleSinkFlushDoesNotBlockOnWin32Pipe)
{
    HANDLE read_h = nullptr;
    HANDLE write_h = nullptr;
    ASSERT_TRUE(CreatePipe(&read_h, &write_h, nullptr, 4096u));

    HANDLE orig_stdout = GetStdHandle(STD_OUTPUT_HANDLE);
    ASSERT_TRUE(SetStdHandle(STD_OUTPUT_HANDLE, write_h));

    auto console_sink = llog::make_console_sink(llog::ConsoleSinkOptions {}.setColorMode(llog::ColorMode::eNever));
    const llog::Record record {
        .m_timestamp = llog::Record::clock_t::now(),
        .m_level = llog::Level::eInfo,
        .m_logger_name = "pipe_test",
        .m_message = "non-blocking-pipe-flush",
        .m_location = std::source_location::current(),
    };
    console_sink.write(record);
    // Must not call FlushFileBuffers on FILE_TYPE_PIPE (which would deadlock with no reader).
    console_sink.flush();

    SetStdHandle(STD_OUTPUT_HANDLE, orig_stdout);
    CloseHandle(write_h);

    std::string captured;
    std::array<char, 512> read_buffer {};
    DWORD bytes_read = 0;
    while (ReadFile(read_h, read_buffer.data(), static_cast<DWORD>(read_buffer.size()), &bytes_read, nullptr) and bytes_read > 0u) {
        captured.append(read_buffer.data(), bytes_read);
    }
    CloseHandle(read_h);
    EXPECT_NE(captured.find("non-blocking-pipe-flush"), std::string::npos);
}
#endif

TEST(Memory, SharedHandleIntrusiveLifecycleAndSizeof)
{
    static_assert(sizeof(llog::Logger) == sizeof(void *));
    static_assert(sizeof(llog::ConsoleSink) == sizeof(void *));
    static_assert(sizeof(llog::FileSink) == sizeof(void *));
    static_assert(sizeof(llog::CallbackSink) == sizeof(void *));
    static_assert(sizeof(llog::AnySink) == sizeof(void *));

    struct TrackedObject
    {
        void addRef() noexcept { m_ref_count.fetch_add(1u, std::memory_order_relaxed); }
        void release() noexcept
        {
            if (m_ref_count.fetch_sub(1u, std::memory_order_acq_rel) == 1u) {
                ++(*m_destroyed_p);
                delete this;
            }
        }

        std::atomic<std::uint32_t> m_ref_count {1u};
        int * m_destroyed_p = nullptr;
        int m_value = 0;
    };

    static_assert(sizeof(llog::SharedHandle<TrackedObject>) == sizeof(void *));

    int destroyed = 0;
    {
        auto first_sh = llog::SharedHandle<TrackedObject>::adopt(new TrackedObject {.m_destroyed_p = &destroyed, .m_value = 77});
        ASSERT_TRUE(static_cast<bool>(first_sh));
        EXPECT_NE(first_sh, nullptr);
        EXPECT_EQ(first_sh->m_value, 77);
        EXPECT_EQ((*first_sh).m_value, 77);
        EXPECT_EQ(first_sh->m_ref_count.load(), 1u);

        const auto copied_sh = first_sh;
        EXPECT_EQ(first_sh, copied_sh);
        EXPECT_EQ(first_sh->m_ref_count.load(), 2u);

        auto retained_sh = llog::SharedHandle<TrackedObject>::retain(first_sh.get());
        EXPECT_EQ(first_sh->m_ref_count.load(), 3u);

        // Same-target copy assignment must be a safe no-op.
        retained_sh = copied_sh;
        EXPECT_EQ(first_sh->m_ref_count.load(), 3u);

        auto moved_sh = std::move(retained_sh);
        EXPECT_EQ(retained_sh, nullptr);
        EXPECT_EQ(moved_sh, first_sh);
        EXPECT_EQ(first_sh->m_ref_count.load(), 3u);

        moved_sh.reset();
        EXPECT_FALSE(static_cast<bool>(moved_sh));
        EXPECT_EQ(first_sh->m_ref_count.load(), 2u);
        EXPECT_EQ(destroyed, 0);
    }
    EXPECT_EQ(destroyed, 1);
}

TEST(Memory, UniqueHandlePointerAndCustomSentinelLifecycle)
{
    static int s_closed_fd = -1;
    static int s_close_count = 0;
    s_closed_fd = -1;
    s_close_count = 0;

    struct FdTraits
    {
        static constexpr int invalid() noexcept { return -1; }
        static constexpr bool isValid(int fd) noexcept { return fd >= 0; }
        static void close(int fd) noexcept { s_closed_fd = fd; ++s_close_count; }
    };

    struct PtrTraits : llog::DefaultUniqueHandleTraits<int *>
    {
        static void close(int * int_p) noexcept { delete int_p; }
    };

    using UniqueFd = llog::UniqueHandle<int, FdTraits>;
    using UniqueIntPtr = llog::UniqueHandle<int *, PtrTraits>;

    static_assert(sizeof(UniqueFd) == sizeof(int));
    static_assert(sizeof(UniqueIntPtr) == sizeof(int *));

    {
        UniqueFd empty_fd {};
        EXPECT_FALSE(static_cast<bool>(empty_fd));
        EXPECT_EQ(empty_fd.get(), -1);

        UniqueFd fd {42};
        ASSERT_TRUE(static_cast<bool>(fd));
        EXPECT_EQ(fd.get(), 42);

        UniqueFd moved_fd {std::move(fd)};
        EXPECT_FALSE(static_cast<bool>(fd));
        EXPECT_EQ(moved_fd.get(), 42);
        EXPECT_EQ(s_close_count, 0);

        // Self-reset with the same valid handle must not close it.
        moved_fd.reset(moved_fd.get());
        EXPECT_EQ(s_close_count, 0);
        EXPECT_EQ(moved_fd.get(), 42);

        const int released_fd = moved_fd.release();
        EXPECT_EQ(released_fd, 42);
        EXPECT_FALSE(static_cast<bool>(moved_fd));
        moved_fd.reset(released_fd);
    }
    EXPECT_EQ(s_close_count, 1);
    EXPECT_EQ(s_closed_fd, 42);

    UniqueIntPtr int_handle {new int {123}};
    ASSERT_TRUE(static_cast<bool>(int_handle));
    EXPECT_NE(int_handle, nullptr);
    EXPECT_EQ(*int_handle, 123);
    int_handle = nullptr;
    EXPECT_EQ(int_handle, nullptr);
}

TEST(Memory, BuiltinSinksShareIntrusiveRefcountWithAnySinkZeroAlloc)
{
    CountingMemoryResource counting_resource {*std::pmr::get_default_resource()};
    int received = 0;
    llog::AnySink any_callback {};
    {
        auto callback_sink = llog::make_callback_sink([&](const llog::Record &) { ++received; }, counting_resource);
        ASSERT_TRUE(static_cast<bool>(callback_sink));
        EXPECT_GT(counting_resource.getAllocCount(), 0u);

        counting_resource.resetCounters();
        any_callback = callback_sink.toAnySink();
        const llog::AnySink any_implicit {callback_sink};
        EXPECT_EQ(any_callback, any_implicit);
        EXPECT_EQ(counting_resource.getAllocCount(), 0u);
        EXPECT_EQ(counting_resource.getAllocBytes(), 0u);
    }
    // Typed CallbackSink was destroyed, yet AnySink keeps the exact same intrusive Impl alive.
    ASSERT_TRUE(static_cast<bool>(any_callback));
    any_callback.write(llog::Record {.m_level = llog::Level::eInfo, .m_message = "alive"});
    EXPECT_EQ(received, 1);

    counting_resource.resetCounters();
    auto console_sink = llog::make_console_sink(llog::ConsoleSinkOptions {}.setColorMode(llog::ColorMode::eNever), counting_resource);
    counting_resource.resetCounters();
    const llog::AnySink any_console_a = console_sink.toAnySink();
    const llog::AnySink any_console_b {console_sink};
    EXPECT_EQ(any_console_a, any_console_b);
    EXPECT_EQ(counting_resource.getAllocCount(), 0u);
}

TEST(Memory, ExactAlignedStorageRequirementsZeroSlack)
{
    const auto tmp_path = std::filesystem::temp_directory_path() / "lcf_log_verify_exact_pmr.log";
    std::error_code ec;
    std::filesystem::remove(tmp_path, ec);

    auto custom_format = llog::FormatOptions::from_sections({
        llog::SectionOptions::timestamp("{Y}-{m}-{d} {H}:{M}:{S}.{ms}"),
        llog::SectionOptions::level("[{1}]"),
        llog::SectionOptions::logger_name("<{}>").setPalette(llog::presets::k_violet_cyan),
        llog::SectionOptions::message(),
        llog::SectionOptions::source_location("({}:{})"),
    });

    llog::LogOptions options;
    options.setLoggerName("exact_pmr_budget_long_logger_name")
        .setLevel(llog::Level::eTrace)
        .setDispatchMode(llog::DispatchMode::eQueued)
        .setQueueCapacity(16u)
        .setBatchCapacity(4u)
        .setMaxMessageBytes(128u)
        .setMaxLineBytes(512u)
        .setTheme(llog::presets::make_neon_prism_theme())
        .setFormat(std::move(custom_format))
        .setConsoleOptions(llog::ConsoleSinkOptions {}.setColorMode(llog::ColorMode::eNever))
        .addFile(llog::FileSinkOptions {tmp_path.string()}.setTruncate(true));

    const llog::StorageRequirements requirements = llog::storage_requirements_of<llog::Logger>(options);
    ASSERT_GT(requirements.getSizeBytes(), 0u);
    ASSERT_GE(requirements.getAlignment(), alignof(void *));

    const llog::StorageRequirements console_requirements = llog::storage_requirements_of<llog::ConsoleSink>(llog::ConsoleSinkOptions {}.setColorMode(llog::ColorMode::eNever));
    EXPECT_GT(console_requirements.getSizeBytes(), 0u);
    const llog::StorageRequirements file_requirements = llog::storage_requirements_of<llog::FileSink>(llog::FileSinkOptions {tmp_path.string()});
    EXPECT_GT(file_requirements.getSizeBytes(), 0u);
    EXPECT_TRUE(llog::storage_requirements_of<llog::FileSink>(llog::FileSinkOptions {}).isEmpty());

    // Allocate an aligned buffer of EXACTLY requirements.getSizeBytes() with zero slack and null upstream.
    struct AlignedDeleter
    {
        std::size_t m_alignment;
        void operator()(std::byte * buffer_p) const noexcept { ::operator delete(buffer_p, std::align_val_t {m_alignment}); }
    };
    std::unique_ptr<std::byte, AlignedDeleter> exact_buffer_up {
        static_cast<std::byte *>(::operator new(requirements.getSizeBytes(), std::align_val_t {requirements.getAlignment()})),
        AlignedDeleter {requirements.getAlignment()},
    };
    std::pmr::monotonic_buffer_resource pool {
        exact_buffer_up.get(), requirements.getSizeBytes(), std::pmr::null_memory_resource()};
    options.setMemoryResource(pool);

    {
        auto expected_logger = llog::make_logger(options);
        ASSERT_TRUE(expected_logger.has_value()) << expected_logger.error().message();
        auto logger = std::move(*expected_logger);
        logger.info("exact budget message #{}", 1);
        logger.requestStop();
        EXPECT_EQ(logger.drainQueued(), 1u);
    }

    const std::string content = read_and_remove_file(tmp_path);
    EXPECT_NE(content.find("exact budget message #1"), std::string::npos);
}
