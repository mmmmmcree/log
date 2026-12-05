#include "library_under_test.h"

#include <gtest/gtest.h>

#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <memory_resource>
#include <sstream>
#include <string>
#include <vector>

namespace llog = lcf::log;

namespace {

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
        void * ptr = m_upstream_p->allocate(bytes, alignment);
        m_alloc_count.fetch_add(1, std::memory_order_relaxed);
        m_alloc_bytes.fetch_add(bytes, std::memory_order_relaxed);
        return ptr;
    }
    void do_deallocate(void * ptr, std::size_t bytes, std::size_t alignment) override
    {
        m_upstream_p->deallocate(ptr, bytes, alignment);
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
    const auto ec = llog::make_error_code(llog::errc::invalid_queue_capacity);
    EXPECT_TRUE(static_cast<bool>(ec));
    EXPECT_EQ(ec, llog::errc::invalid_queue_capacity);
    EXPECT_STREQ(ec.category().name(), "lcf.log");
    EXPECT_FALSE(ec.message().empty());

    const auto empty_path_ec = llog::make_error_code(llog::errc::empty_file_path);
    EXPECT_EQ(empty_path_ec, llog::errc::empty_file_path);
    EXPECT_NE(ec, empty_path_ec);
}

TEST(Presets, SamplePaletteAndWrap)
{
    const auto & vc = llog::presets::k_violet_cyan;
    ASSERT_EQ(vc.size(), 3u);
    EXPECT_EQ(llog::sample_palette(vc, 0.0), llog::rgb(0x9566FF));
    EXPECT_EQ(llog::sample_palette(vc, 0.5), llog::rgb(0x478FFF));
    EXPECT_EQ(llog::sample_palette(vc, 1.0), llog::rgb(0x03EDF9));

    // Open palette ping-pongs cleanly when wrap=true.
    EXPECT_EQ(llog::sample_palette(vc, 0.0, true), llog::rgb(0x9566FF));
    EXPECT_EQ(llog::sample_palette(vc, 0.5, true), llog::rgb(0x03EDF9));

    // Closed-loop prism rainbow wraps seamlessly.
    const auto & prism = llog::presets::k_prism_rainbow;
    ASSERT_EQ(prism.size(), 9u);
    EXPECT_EQ(prism.front(), prism.back());
    EXPECT_EQ(llog::sample_palette(prism, 0.0, true), prism.front());
    EXPECT_EQ(llog::sample_palette(prism, 1.0, true), prism.front());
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
    llog::Record rec {
        .m_timestamp = llog::Record::clock_t::now(),
        .m_level = llog::Level::eInfo,
        .m_logger_name = "demo_app",
        .m_message = "hello world",
        .m_location = std::source_location::current(),
        .m_thread_id = 42,
    };

    auto fmt = llog::FormatOptions::make_default();
    fmt.setSectionEnabled(llog::SectionKind::eSourceLocation, true);

    const std::string plain = llog::format_record_plain(rec, fmt);
    const std::size_t name_pos = plain.find("[demo_app]");
    const std::size_t level_pos = plain.find("[INFO ]");
    const std::size_t msg_pos = plain.find("hello world");
    const std::size_t loc_pos = plain.find("(headers_test.cpp:");

    ASSERT_NE(name_pos, std::string::npos);
    ASSERT_NE(level_pos, std::string::npos);
    ASSERT_NE(msg_pos, std::string::npos);
    ASSERT_NE(loc_pos, std::string::npos);
    EXPECT_LT(name_pos, level_pos);
    EXPECT_LT(level_pos, msg_pos);
    EXPECT_LT(msg_pos, loc_pos);

    const auto theme = llog::presets::make_neon_prism_theme();
    const std::string ansi = llog::format_record_ansi(rec, fmt, theme);
    // Timestamp (#54877E -> 84;135;126), LoggerName (#4EC4CF -> 78;196;207), SourceLocation (#9A86B8 -> 154;134;184).
    EXPECT_NE(ansi.find("\x1b[38;2;84;135;126m"), std::string::npos);
    EXPECT_NE(ansi.find("\x1b[38;2;78;196;207m"), std::string::npos);
    EXPECT_NE(ansi.find("\x1b[38;2;154;134;184m"), std::string::npos);
    EXPECT_LT(ansi.find("hello world"), ansi.find("headers_test.cpp"));
}

TEST(Format, OptionalSectionsCanAllBeDisabledWhileMessageRemainsMandatory)
{
    llog::Record rec {
        .m_timestamp = llog::Record::clock_t::now(),
        .m_level = llog::Level::eError,
        .m_logger_name = "app",
        .m_message = "only payload",
        .m_location = std::source_location::current(),
        .m_thread_id = 99,
    };

    // Disabling eMessage on SectionOptions or FormatOptions is ignored.
    auto msg_sec = llog::SectionOptions::message();
    EXPECT_TRUE(msg_sec.isRequired());
    EXPECT_FALSE(msg_sec.isOptional());
    msg_sec.setEnabled(false);
    EXPECT_TRUE(msg_sec.isEnabled());

    llog::FormatOptions only_message;
    only_message
        .setSectionEnabled(llog::SectionKind::eTimestamp, false)
        .setSectionEnabled(llog::SectionKind::eThreadId, false)
        .setSectionEnabled(llog::SectionKind::eLoggerName, false)
        .setSectionEnabled(llog::SectionKind::eLevel, false)
        .setSectionEnabled(llog::SectionKind::eSourceLocation, false)
        .setSectionEnabled(llog::SectionKind::eMessage, false);
    EXPECT_TRUE(only_message.isSectionEnabled(llog::SectionKind::eMessage));
    EXPECT_EQ(llog::format_record_plain(rec, only_message), "only payload\n");

    // Omitting eMessage in setSections / setSectionOrder automatically preserves eMessage.
    auto missing_msg = llog::FormatOptions::from_sections({llog::SectionOptions::level("[{1}]")});
    EXPECT_EQ(llog::format_record_plain(rec, missing_msg), "[ERR] only payload\n");

    missing_msg.setSectionOrder({llog::SectionKind::eLoggerName});
    EXPECT_EQ(llog::format_record_plain(rec, missing_msg), "[app] only payload\n");

    // Even after clearSections(), formatting still emits the user's message.
    missing_msg.clearSections();
    EXPECT_EQ(llog::format_record_plain(rec, missing_msg), "only payload\n");
}

TEST(Format, CustomSectionOrderFormatColorsAndInvalidFormatFallback)
{
    llog::Record rec {
        .m_timestamp = llog::Record::clock_t::now(),
        .m_level = llog::Level::eWarn,
        .m_logger_name = "net",
        .m_message = "packet delayed",
        .m_location = std::source_location::current(),
        .m_thread_id = 7,
    };

    auto fmt = llog::FormatOptions::from_sections({
        llog::SectionOptions::level("<{1}>"),
        llog::SectionOptions::thread_id("T{:03}").setColor(llog::rgb(0x112233)),
        llog::SectionOptions::logger_name("{{{}}}").setPalette(llog::presets::k_rose_ice),
        llog::SectionOptions::literal("|").setColor(llog::rgb(0x445566)),
        llog::SectionOptions::message().setColorMode(llog::SectionColorMode::eLevelPalette),
        llog::SectionOptions::source_location("@{}:{}").setColor(llog::rgb(0x778899)),
    });

    const std::string plain = llog::format_record_plain(rec, fmt);
    EXPECT_EQ(plain.find("<WRN> T007 {net} | packet delayed @headers_test.cpp:"), 0u);

    const std::string ansi = llog::format_record_ansi(rec, fmt, llog::presets::make_neon_prism_theme());
    EXPECT_NE(ansi.find("\x1b[38;2;17;34;51mT007\x1b[0m"), std::string::npos);
    EXPECT_NE(ansi.find("\x1b[38;2;68;85;102m|\x1b[0m"), std::string::npos);
    EXPECT_NE(ansi.find("\x1b[38;2;119;136;153m@headers_test.cpp:"), std::string::npos);

    // Reordering via setSectionOrder preserves customized format/color settings.
    fmt.setSectionOrder({
        llog::SectionKind::eSourceLocation,
        llog::SectionKind::eLevel,
        llog::SectionKind::eMessage,
    });
    const std::string reordered = llog::format_record_plain(rec, fmt);
    EXPECT_EQ(reordered.find("@headers_test.cpp:"), 0u);
    EXPECT_LT(reordered.find("<WRN>"), reordered.find("packet delayed"));

    // Invalid runtime format string safely falls back instead of throwing.
    fmt.setSectionFormat(llog::SectionKind::eLevel, "{unclosed");
    const std::string safe = llog::format_record_plain(rec, fmt);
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

    std::vector<llog::Level> captured;
    auto sink_sp = llog::make_callback_sink([&](const llog::Record & rec) {
        captured.push_back(rec.m_level);
    });

    llog::LogOptions options;
    options.setLoggerName("compile_lvl")
        .setLevel(llog::Level::eTrace)
        .disableConsole()
        .addSink(sink_sp);

    auto created = llog::Logger::create(std::move(options));
    ASSERT_TRUE(created.has_value());
    auto logger = std::move(*created);

    logger.trace("trace {}", 1);
    logger.debug("debug {}", 2);
    logger.info("info {}", 3);
    logger.warn("warn {}", 4);

    std::vector<llog::Level> expected;
    if constexpr (llog::is_compiled_level(llog::Level::eTrace)) { expected.push_back(llog::Level::eTrace); }
    if constexpr (llog::is_compiled_level(llog::Level::eDebug)) { expected.push_back(llog::Level::eDebug); }
    if constexpr (llog::is_compiled_level(llog::Level::eInfo))  { expected.push_back(llog::Level::eInfo); }
    if constexpr (llog::is_compiled_level(llog::Level::eWarn))  { expected.push_back(llog::Level::eWarn); }
    EXPECT_EQ(captured, expected);
}

TEST(Memory, FixedPmrResourceZeroAllocationsOnSteadyStateAndOomHandling)
{
    const auto tmp_path = std::filesystem::temp_directory_path() / "lcf_log_verify_pmr.log";
    std::error_code ec;
    std::filesystem::remove(tmp_path, ec);

    // Undersized fixed buffer fails cleanly with errc::out_of_memory.
    {
        std::array<std::byte, 32> tiny_buf {};
        std::pmr::monotonic_buffer_resource tiny_pool {
            tiny_buf.data(), tiny_buf.size(), std::pmr::null_memory_resource()};
        llog::LogOptions tiny_opts;
        tiny_opts.setLoggerName("tiny")
            .setDispatchMode(llog::DispatchMode::eQueued)
            .setQueueCapacity(16)
            .setMemoryResource(tiny_pool)
            .disableConsole();
        auto res = llog::Logger::create(std::move(tiny_opts));
        ASSERT_FALSE(res.has_value());
        EXPECT_EQ(res.error(), llog::errc::out_of_memory);
    }

    // Exact buffer from LogOptions::getStorageRequirements() with null_memory_resource() upstream.
    llog::LogOptions options;
    options.setLoggerName("pmr_queued")
        .setLevel(llog::Level::eInfo)
        .setDispatchMode(llog::DispatchMode::eQueued)
        .setQueueCapacity(32)
        .setBatchCapacity(8)
        .setMaxMessageBytes(128)
        .setMaxLineBytes(512)
        .setTheme(llog::presets::make_neon_prism_theme().setRainbowQuotedStrings(true))
        .disableConsole()
        .addFile(llog::FileSinkOptions {tmp_path.string()}
            .setTruncate(true)
            .setFlushOnWrite(false));

    const llog::StorageRequirements req = options.getStorageRequirements();
    ASSERT_GT(req.m_size_in_bytes, 0u);

    std::vector<std::byte> storage(req.m_size_in_bytes + req.m_alignment);
    std::pmr::monotonic_buffer_resource pool {
        storage.data(), storage.size(), std::pmr::null_memory_resource()};
    CountingMemoryResource counting_res {pool};
    options.setMemoryResource(counting_res);

    {
        auto created = llog::Logger::create(std::move(options));
        ASSERT_TRUE(created.has_value()) << created.error().message();
        auto logger = std::move(*created);
        EXPECT_GT(counting_res.getAllocCount(), 0u);

        // Steady-state logging, batching, truncation, and draining perform ZERO PMR allocations.
        counting_res.resetCounters();

        for (int i = 0; i < 20; ++i) {
            logger.info<llog::rainbow>("固定资源日志 #{} \"quoted\" UTF-8 彩虹", i);
        }
        // Oversized message cleanly truncates at UTF-8 boundary without allocating.
        const std::string long_msg(300, 'A');
        logger.warn("overflow: {}", long_msg);

        const auto report1 = logger.driveBatch(8);
        EXPECT_TRUE(report1.isSucceeded());
        EXPECT_EQ(report1.getCount(), 8u);

        logger.requestStop();
        const auto drained = logger.drainAll();
        EXPECT_TRUE(drained.isStopped());
        EXPECT_EQ(drained.getCount(), 13u);

        EXPECT_EQ(counting_res.getAllocCount(), 0u);
        EXPECT_EQ(counting_res.getAllocBytes(), 0u);
    }

    std::ifstream ifs {tmp_path, std::ios::binary};
    ASSERT_TRUE(ifs.is_open());
    std::ostringstream oss;
    oss << ifs.rdbuf();
    const std::string content = oss.str();
    ifs.close();
    std::filesystem::remove(tmp_path, ec);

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
    auto sink_sp = llog::make_callback_sink([&](const llog::Record & rec) {
        records.push_back(Captured {
            .m_level = rec.m_level,
            .m_logger_name = std::string {rec.m_logger_name},
            .m_message = std::string {rec.m_message},
            .m_file = rec.m_location.file_name(),
            .m_line = rec.m_location.line(),
            .m_style = rec.m_style,
            .m_custom_stop_count = rec.m_custom_palette.size(),
            .m_first_custom_stop = rec.m_custom_palette.empty() ? llog::Rgb {} : rec.m_custom_palette.front(),
        });
    });

    llog::LogOptions options;
    options.setLoggerName("engine")
        .setLevel(llog::Level::eInfo)
        .disableConsole()
        .addSink(sink_sp);

    auto created = llog::Logger::create(std::move(options));
    ASSERT_TRUE(created.has_value());
    auto logger = std::move(*created);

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

    // Verify compile-time rgb(0xhex) and single-stop ANSI rendering.
    static_assert(llog::rgb(0x3eb498) == llog::Rgb {62, 180, 152});
    const std::array<llog::Rgb, 1> single_mint {llog::rgb(0x3eb498)};
    llog::Record ansi_rec {
        .m_level = llog::Level::eInfo,
        .m_message = "mint text",
        .m_custom_palette = single_mint,
    };
    const std::string ansi_line = llog::format_record_ansi(ansi_rec);
    EXPECT_NE(ansi_line.find("\x1b[38;2;62;180;152mmint text\x1b[0m"), std::string::npos);
}

TEST(Logger, QueuedDispatchWakeableDriveOneAndOverflow)
{
    struct CountingWakeable
    {
        std::atomic<int> m_wakes {0};
        void wake() noexcept { m_wakes.fetch_add(1, std::memory_order_relaxed); }
    };

    CountingWakeable wakeable;
    std::vector<std::string> delivered;
    auto sink_sp = llog::make_callback_sink([&](const llog::Record & rec) {
        delivered.emplace_back(rec.m_message);
    });

    llog::LogOptions options;
    options.setLoggerName("queued")
        .setLevel(llog::Level::eTrace)
        .setDispatchMode(llog::DispatchMode::eQueued)
        .setQueueCapacity(2)
        .setOverflowPolicy(llog::OverflowPolicy::eDropOldest)
        .setWakeTarget(wakeable)
        .disableConsole()
        .addSink(sink_sp);

    auto created = llog::Logger::create(std::move(options));
    ASSERT_TRUE(created.has_value());
    auto logger = std::move(*created);

    EXPECT_TRUE(logger.isIdle());
    EXPECT_TRUE(logger.canWait());
    EXPECT_TRUE(logger.driveOne().isIdle());

    logger.info("msg-1");
    logger.info<llog::rainbow>("msg-2");
    logger.info<llog::presets::k_violet_cyan>("msg-3"); // overwrites msg-1

    EXPECT_TRUE(delivered.empty());
    EXPECT_FALSE(logger.isIdle());
    EXPECT_FALSE(logger.canWait());
    EXPECT_EQ(logger.getPendingCount(), 2u);
    EXPECT_EQ(logger.getDroppedCount(), 1u);
    EXPECT_EQ(wakeable.m_wakes.load(), 3);

    const auto step1 = logger.driveOne();
    EXPECT_TRUE(step1.isSucceeded());
    EXPECT_EQ(step1.getCount(), 1u);
    ASSERT_EQ(delivered.size(), 1u);
    EXPECT_EQ(delivered[0], "msg-2");

    logger.requestStop();
    EXPECT_EQ(wakeable.m_wakes.load(), 4);
    EXPECT_FALSE(logger.isStopped()); // msg-3 still pending

    const auto drained = logger.drainAll();
    EXPECT_TRUE(drained.isStopped());
    EXPECT_EQ(drained.getCount(), 1u);
    EXPECT_TRUE(logger.isIdle());
    EXPECT_TRUE(logger.isStopped());
    ASSERT_EQ(delivered.size(), 2u);
    EXPECT_EQ(delivered[1], "msg-3");
}

TEST(Module, ConfigureAppliesGloballyAndRejectsInvalidOptions)
{
    llog::LogOptions bad;
    bad.setDispatchMode(llog::DispatchMode::eQueued).setQueueCapacity(0).disableConsole();
    const auto bad_ec = llog::configure(std::move(bad));
    EXPECT_EQ(bad_ec, llog::errc::invalid_queue_capacity);

    std::vector<std::string> messages;
    auto sink_sp = llog::make_callback_sink([&](const llog::Record & rec) {
        messages.emplace_back(rec.m_message);
    });

    llog::LogOptions good;
    good.setLoggerName("global_app")
        .setLevel(llog::Level::eWarn)
        .disableConsole()
        .addSink(sink_sp);
    ASSERT_FALSE(static_cast<bool>(llog::configure(std::move(good))));
    EXPECT_TRUE(llog::is_configured());

    llog::info("filtered out");
    llog::warn<llog::rainbow>("kept {}", 1);
    EXPECT_EQ(messages.size(), 1u);
    EXPECT_EQ(messages[0], "kept 1");

    llog::shutdown();
    EXPECT_FALSE(llog::is_configured());
}

TEST(Sink, FileSinkWritesPlainTextWithoutAnsiAndHonorsCustomFormat)
{
    auto empty_res = llog::try_make_file_sink(llog::FileSinkOptions {});
    ASSERT_FALSE(empty_res.has_value());
    EXPECT_EQ(empty_res.error(), llog::errc::empty_file_path);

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

    auto created = llog::Logger::create(std::move(options));
    ASSERT_TRUE(created.has_value()) << created.error().message();
    auto logger = std::move(*created);
    ASSERT_EQ(logger.getFileSinkCount(), 1u);
    auto file_sink = logger.getFileSink(0);
    ASSERT_TRUE(static_cast<bool>(file_sink));
    EXPECT_EQ(file_sink.getPath(), tmp_path.string());
    EXPECT_TRUE(file_sink.flushesOnWrite());

    logger.info<llog::rainbow>("彩虹日志 \"quoted\" {}", 123);
    logger.error("plain error {}", "boom");
    logger.flush();

    std::ifstream ifs {tmp_path, std::ios::binary};
    ASSERT_TRUE(ifs.is_open());
    std::ostringstream oss;
    oss << ifs.rdbuf();
    const std::string content = oss.str();
    ifs.close();
    std::filesystem::remove(tmp_path, ec);

    EXPECT_EQ(content.find('\x1b'), std::string::npos);
    const std::size_t line1 = content.find("[INF] <file_test> 彩虹日志 \"quoted\" 123 @headers_test.cpp:");
    const std::size_t line2 = content.find("[ERR] <file_test> plain error boom @headers_test.cpp:");
    EXPECT_NE(line1, std::string::npos);
    EXPECT_NE(line2, std::string::npos);
}

TEST(Sink, ConsoleSinkThemeFormatAndColorMode)
{
    auto console = llog::make_console_sink(llog::ConsoleSinkOptions {}.setColorMode(llog::ColorMode::eNever));
    ASSERT_TRUE(static_cast<bool>(console));
    EXPECT_EQ(console.getColorMode(), llog::ColorMode::eNever);
    EXPECT_FALSE(console.isColorEnabled());

    console.setColorMode(llog::ColorMode::eAlways);
    EXPECT_EQ(console.getColorMode(), llog::ColorMode::eAlways);
    EXPECT_TRUE(console.isColorEnabled());

    auto custom = llog::presets::make_neon_prism_theme();
    custom.setRainbowQuotedStrings(true);
    console.setTheme(custom);
    EXPECT_TRUE(console.getTheme().hasRainbowQuotedStrings());

    auto fmt = llog::FormatOptions::make_default();
    fmt.setSectionFormat(llog::SectionKind::eSourceLocation, "@{}:{}");
    console.setFormat(fmt);
    const auto * loc_p = console.getFormat().findSection(llog::SectionKind::eSourceLocation);
    ASSERT_NE(loc_p, nullptr);
    EXPECT_EQ(loc_p->getFormat(), "@{}:{}");
}

TEST(Sink, CustomNonInheritedSinkViaAnySink)
{
    struct PlainSink
    {
        std::vector<std::string> * m_out_p;
        int * m_flushes_p;
        void write(const llog::Record & rec) { m_out_p->emplace_back(rec.m_message); }
        void flush() { ++(*m_flushes_p); }
    };

    struct FilteringSink
    {
        std::vector<std::string> * m_out_p;
        bool shouldLog(llog::Level level) const noexcept { return level >= llog::Level::eError; }
        void write(const llog::Record & rec) { m_out_p->emplace_back(rec.m_message); }
        void flush() {}
    };

    static_assert(llog::sink_c<PlainSink>);
    static_assert(llog::sink_c<FilteringSink>);

    std::vector<std::string> plain_msgs;
    std::vector<std::string> filtered_msgs;
    int flushes = 0;

    llog::LogOptions options;
    options.setLoggerName("custom_sink")
        .setLevel(llog::Level::eTrace)
        .disableConsole()
        .addSink(PlainSink {&plain_msgs, &flushes})
        .addSink(std::make_shared<FilteringSink>(FilteringSink {&filtered_msgs}));

    auto created = llog::Logger::create(std::move(options));
    ASSERT_TRUE(created.has_value());
    auto logger = std::move(*created);

    logger.info("info-msg");
    logger.error("error-msg");
    logger.flush();

    ASSERT_EQ(plain_msgs.size(), 2u);
    EXPECT_EQ(plain_msgs[0], "info-msg");
    EXPECT_EQ(plain_msgs[1], "error-msg");
    EXPECT_GE(flushes, 1);

    ASSERT_EQ(filtered_msgs.size(), 1u);
    EXPECT_EQ(filtered_msgs[0], "error-msg");
}
