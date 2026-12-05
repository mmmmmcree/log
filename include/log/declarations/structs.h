#pragma once

#include <log/config/macros.h>
#include <log/declarations/concepts.h>
#include <log/declarations/enums.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <format>
#include <memory>
#include <source_location>
#include <span>
#include <string_view>
#include <system_error>
#include <type_traits>
#include <vector>

LCF_LOG_EXPORT
namespace lcf::log {

struct Rgb
{
    std::uint8_t m_r = 255;
    std::uint8_t m_g = 255;
    std::uint8_t m_b = 255;

    constexpr bool operator==(const Rgb &) const noexcept = default;
};

constexpr Rgb rgb(std::uint32_t hex) noexcept
{
    return Rgb {
        static_cast<std::uint8_t>((hex >> 16) & 0xFFu),
        static_cast<std::uint8_t>((hex >> 8) & 0xFFu),
        static_cast<std::uint8_t>(hex & 0xFFu),
    };
}

namespace details {

// Non-constexpr sentinel declarations produce clear compile-time diagnostics in consteval parsers.
void invalid_hex_color_literal();
void invalid_hex_color_value();

consteval std::uint8_t parse_hex_nibble(char ch)
{
    if (ch >= '0' and ch <= '9') { return static_cast<std::uint8_t>(ch - '0'); }
    if (ch >= 'a' and ch <= 'f') { return static_cast<std::uint8_t>(10 + (ch - 'a')); }
    if (ch >= 'A' and ch <= 'F') { return static_cast<std::uint8_t>(10 + (ch - 'A')); }
    invalid_hex_color_literal();
    return 0;
}

template <std::size_t N>
consteval Rgb parse_hex_rgb_literal(const char (&hex_str)[N])
{
    if (N < 2 or hex_str[N - 1] != '\0') { invalid_hex_color_literal(); }
    std::size_t start = 0;
    std::size_t len = N - 1;
    if (hex_str[0] == '#') {
        start = 1;
        --len;
    }
    if (len == 6) {
        const auto r = static_cast<std::uint8_t>((parse_hex_nibble(hex_str[start + 0]) << 4) | parse_hex_nibble(hex_str[start + 1]));
        const auto g = static_cast<std::uint8_t>((parse_hex_nibble(hex_str[start + 2]) << 4) | parse_hex_nibble(hex_str[start + 3]));
        const auto b = static_cast<std::uint8_t>((parse_hex_nibble(hex_str[start + 4]) << 4) | parse_hex_nibble(hex_str[start + 5]));
        return Rgb {r, g, b};
    }
    if (len == 3) {
        const auto r = static_cast<std::uint8_t>(parse_hex_nibble(hex_str[start + 0]) * 17u);
        const auto g = static_cast<std::uint8_t>(parse_hex_nibble(hex_str[start + 1]) * 17u);
        const auto b = static_cast<std::uint8_t>(parse_hex_nibble(hex_str[start + 2]) * 17u);
        return Rgb {r, g, b};
    }
    invalid_hex_color_literal();
    return Rgb {};
}

template <std::integral Int>
consteval Rgb parse_hex_rgb_int(Int value)
{
    if constexpr (std::signed_integral<Int>) {
        if (value < 0) { invalid_hex_color_value(); }
    }
    const auto u = static_cast<std::uint64_t>(value);
    if (u > 0xFFFFFFu) { invalid_hex_color_value(); }
    return rgb(static_cast<std::uint32_t>(u));
}

} // namespace details

// Compile-time CSS hex color parser: rgb("#3eb498"), rgb("3eb498"), rgb("#3eb").
template <std::size_t N>
consteval Rgb rgb(const char (&hex_str)[N])
{
    return details::parse_hex_rgb_literal(hex_str);
}

// Structural NTTP wrapper accepting:
//   - TextStyle tags:        info<rainbow>(...), info<accent>(...)
//   - Named/solid Rgb:       info<green>(...), info<rgb(0x3EB498)>(...)
//   - Hex string literals:   info<"#3eb498">(...), info<"#3eb">(...)
//   - 24-bit hex integers:   info<0x3eb498>(...)
//   - Gradient stop arrays:  info<presets::k_rose_ice>(...)
struct ColorStyle
{
    static constexpr std::size_t k_max_stops = 16;

    TextStyle m_style = TextStyle::eDefault;
    std::size_t m_stop_count = 0;
    Rgb m_stops[k_max_stops] {};

    consteval ColorStyle(TextStyle style = TextStyle::eDefault) noexcept :
        m_style(style) {}

    consteval ColorStyle(Rgb color) noexcept :
        m_style(TextStyle::eDefault),
        m_stop_count(1),
        m_stops {color} {}

    template <std::integral Int>
    requires (not std::same_as<std::remove_cv_t<Int>, bool>)
    consteval ColorStyle(Int hex_rgb) :
        m_style(TextStyle::eDefault),
        m_stop_count(1),
        m_stops {details::parse_hex_rgb_int(hex_rgb)} {}

    template <std::size_t N>
    consteval ColorStyle(const char (&hex_str)[N]) :
        m_style(TextStyle::eDefault),
        m_stop_count(1),
        m_stops {details::parse_hex_rgb_literal(hex_str)} {}

    template <std::size_t N>
    requires (N > 0 and N <= k_max_stops)
    consteval ColorStyle(const std::array<Rgb, N> & stops) noexcept :
        m_style(TextStyle::eDefault),
        m_stop_count(N)
    {
        for (std::size_t i = 0; i < N; ++i) { m_stops[i] = stops[i]; }
    }

    template <std::size_t N>
    consteval std::array<Rgb, N> toArray() const noexcept
    {
        std::array<Rgb, N> out {};
        for (std::size_t i = 0; i < N; ++i) { out[i] = m_stops[i]; }
        return out;
    }
};

using Palette = std::vector<Rgb>;

// Mirrors lcf::async::StorageRequirements for exact PMR buffer sizing.
struct StorageRequirements
{
    template <typename Value>
    static constexpr StorageRequirements for_type(std::size_t count = 1) noexcept
    { return count ? StorageRequirements {sizeof(Value) * count, alignof(Value)} : StorageRequirements {}; }

    constexpr StorageRequirements & operator+=(StorageRequirements right) noexcept
    {
        if (right.m_size_in_bytes == 0) { return *this; }
        const std::size_t alignment = right.m_alignment;
        const std::size_t padding = (alignment - m_size_in_bytes % alignment) % alignment;
        m_size_in_bytes += padding + right.m_size_in_bytes;
        m_alignment = std::max(m_alignment, alignment);
        return *this;
    }

    std::size_t m_size_in_bytes = 0;
    std::size_t m_alignment = 1;
};

constexpr StorageRequirements operator+(StorageRequirements left, StorageRequirements right) noexcept
{ return left += right; }

// Mirrors lcf::async::StepReport for cooperative host / service driving.
class StepReport
{
public:
    ~StepReport() noexcept = default;
    StepReport() noexcept = default;
    StepReport(const StepReport &) noexcept = default;
    StepReport(StepReport &&) noexcept = default;
    StepReport & operator=(const StepReport &) noexcept = default;
    StepReport & operator=(StepReport &&) noexcept = default;
public:
    static constexpr StepReport make_from_idle() noexcept { return {}; }
    static constexpr StepReport make_from_succeeded(std::uint64_t count = 1) noexcept
    { return {StepStatus::eSucceeded, count, {}}; }
    static constexpr StepReport make_from_stopped(std::uint64_t count = 0) noexcept
    { return {StepStatus::eStopped, count, {}}; }
    static StepReport make_from_error_code(std::error_code ec, std::uint64_t count = 0) noexcept
    { return {ec ? StepStatus::eFailed : (count ? StepStatus::eSucceeded : StepStatus::eIdle), count, ec}; }
public:
    constexpr StepStatus getStatus() const noexcept { return m_status; }
    constexpr bool isIdle() const noexcept { return m_status == StepStatus::eIdle; }
    constexpr bool isSucceeded() const noexcept { return m_status == StepStatus::eSucceeded; }
    constexpr bool isStopped() const noexcept { return m_status == StepStatus::eStopped; }
    constexpr bool isFailed() const noexcept { return m_status == StepStatus::eFailed; }
    constexpr std::uint64_t getCount() const noexcept { return m_count; }
    std::error_code getErrorCode() const noexcept { return m_error_code; }
private:
    constexpr StepReport(StepStatus status, std::uint64_t count, std::error_code ec) noexcept :
        m_status(status), m_count(count), m_error_code(ec) {}
private:
    StepStatus m_status = StepStatus::eIdle;
    std::uint64_t m_count = 0;
    std::error_code m_error_code {};
};

// Non-owning type-erased wake target (compatible with lcf::async::notify::AnyWakeableRef).
// The borrowed wake target must outlive queued logging until shutdown / requestStop + drainAll.
class AnyWakeableRef
{
public:
    ~AnyWakeableRef() noexcept = default;
    AnyWakeableRef() noexcept = default;
    template <wakeable_c Wakeable>
    requires (not std::same_as<std::remove_cv_t<Wakeable>, AnyWakeableRef>) and (not std::is_const_v<Wakeable>)
    explicit AnyWakeableRef(Wakeable & wakeable) noexcept :
        m_wakeable_p(std::addressof(wakeable)),
        m_wake_f([](void * wakeable_p) noexcept { static_cast<Wakeable *>(wakeable_p)->wake(); }) {}
    AnyWakeableRef(const AnyWakeableRef &) noexcept = default;
    AnyWakeableRef(AnyWakeableRef &&) noexcept = default;
    AnyWakeableRef & operator=(const AnyWakeableRef &) noexcept = default;
    AnyWakeableRef & operator=(AnyWakeableRef &&) noexcept = default;
public:
    explicit operator bool() const noexcept { return m_wake_f != nullptr; }
    void wake() const noexcept { if (m_wake_f) { m_wake_f(m_wakeable_p); } }
private:
    void * m_wakeable_p = nullptr;
    void (*m_wake_f)(void *) noexcept = nullptr;
};

// Pure log record carrying unstyled UTF-8 payload.
// Styling is strictly deferred to terminal sinks so file/structured sinks stay clean.
struct Record
{
    using clock_t = std::chrono::system_clock;

    clock_t::time_point m_timestamp {};
    Level m_level = Level::eInfo;
    std::string_view m_logger_name {};
    std::string_view m_message {};
    std::source_location m_location {};
    std::uint64_t m_thread_id = 0;
    TextStyle m_style = TextStyle::eDefault;
    std::span<const Rgb> m_custom_palette {};
};

template <typename... Args>
struct FormatLocation
{
    std::format_string<Args...> m_format;
    std::source_location m_location;

    template <typename S>
    requires std::convertible_to<const S &, std::string_view>
    consteval FormatLocation(
        const S & format_str,
        std::source_location location = std::source_location::current()) :
        m_format(format_str), m_location(location) {}
};

// When level L is compiled out (L < k_compiled_min_level), skip capturing source_location
// while retaining compile-time format string verification.
template <Level L, typename... Args>
using ActiveFormatLocation = std::conditional_t<
    is_compiled_level(L),
    FormatLocation<Args...>,
    std::format_string<Args...>>;

} // namespace lcf::log
