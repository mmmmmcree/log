#pragma once

#include <log/config/defaults.h>
#include <log/config/macros.h>
#include <log/declarations/enums.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <format>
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
    constexpr std::uint8_t getR() const noexcept { return m_r; }
    constexpr std::uint8_t getG() const noexcept { return m_g; }
    constexpr std::uint8_t getB() const noexcept { return m_b; }
    constexpr std::uint32_t toHex() const noexcept
    {
        return (static_cast<std::uint32_t>(m_r) << 16) | (static_cast<std::uint32_t>(m_g) << 8) | static_cast<std::uint32_t>(m_b);
    }
    constexpr bool operator==(const Rgb &) const noexcept = default;

    std::uint8_t m_r = 255;
    std::uint8_t m_g = 255;
    std::uint8_t m_b = 255;
};

constexpr Rgb rgb(std::uint32_t hex) noexcept
{
    return Rgb {static_cast<std::uint8_t>((hex >> 16) & 0xFFu), static_cast<std::uint8_t>((hex >> 8) & 0xFFu), static_cast<std::uint8_t>(hex & 0xFFu)};
}

namespace details {

// Non-constexpr sentinel produces a compile-time diagnostic for out-of-range hex RGB values.
void invalid_hex_color_value();

template <std::integral Int>
consteval Rgb parse_hex_rgb_int(Int value)
{
    if constexpr (std::signed_integral<Int>) { if (value < 0) { invalid_hex_color_value(); } }
    const auto u = static_cast<std::uint64_t>(value);
    if (u > 0xFFFFFFu) { invalid_hex_color_value(); }
    return rgb(static_cast<std::uint32_t>(u));
}

} // namespace details

struct ColorStyle
{
    static constexpr std::size_t k_max_stops = config::k_max_color_stops;

    consteval ColorStyle(TextStyle style = TextStyle::eDefault) noexcept : m_style(style) {}
    consteval ColorStyle(Rgb color) noexcept : m_style(TextStyle::eDefault), m_stop_count(1), m_stops {color} {}

    template <std::integral Int>
    requires (not std::same_as<std::remove_cv_t<Int>, bool>)
    consteval ColorStyle(Int hex_rgb) : m_style(TextStyle::eDefault), m_stop_count(1), m_stops {details::parse_hex_rgb_int(hex_rgb)} {}

    template <std::size_t N>
    requires (N > 0 and N <= k_max_stops)
    consteval ColorStyle(const std::array<Rgb, N> & stops) noexcept : m_style(TextStyle::eDefault), m_stop_count(N)
    {
        std::ranges::copy(stops, m_stops);
    }

    constexpr TextStyle getStyle() const noexcept { return m_style; }
    constexpr std::size_t getStopCount() const noexcept { return m_stop_count; }
    constexpr bool hasCustomStops() const noexcept { return m_stop_count > 0; }
    constexpr std::span<const Rgb> getStops() const noexcept { return {m_stops, m_stop_count}; }

    template <std::size_t N>
    requires (N <= k_max_stops)
    consteval std::array<Rgb, N> toArray() const noexcept
    {
        std::array<Rgb, N> out {};
        std::ranges::copy_n(m_stops, N, out.begin());
        return out;
    }

    TextStyle m_style = TextStyle::eDefault;
    std::size_t m_stop_count = 0;
    Rgb m_stops[k_max_stops] {};
};

using Palette = std::vector<Rgb>;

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
    constexpr std::size_t getSizeInBytes() const noexcept { return m_size_in_bytes; }
    constexpr std::size_t getAlignment() const noexcept { return m_alignment; }
    constexpr bool isEmpty() const noexcept { return m_size_in_bytes == 0; }
    constexpr bool operator==(const StorageRequirements &) const noexcept = default;

    std::size_t m_size_in_bytes = 0;
    std::size_t m_alignment = 1;
};

constexpr StorageRequirements operator+(StorageRequirements left, StorageRequirements right) noexcept
{ return left += right; }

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

// Styling is deferred to terminal sinks so file/structured sinks receive unstyled UTF-8.
struct Record
{
    using clock_t = std::chrono::system_clock;

    constexpr clock_t::time_point getTimestamp() const noexcept { return m_timestamp; }
    constexpr Level getLevel() const noexcept { return m_level; }
    constexpr std::string_view getLoggerName() const noexcept { return m_logger_name; }
    constexpr std::string_view getMessage() const noexcept { return m_message; }
    constexpr const std::source_location & getLocation() const noexcept { return m_location; }
    constexpr std::uint64_t getThreadId() const noexcept { return m_thread_id; }
    constexpr TextStyle getStyle() const noexcept { return m_style; }
    constexpr std::span<const Rgb> getCustomPalette() const noexcept { return m_custom_palette; }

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
    template <typename S>
    requires std::convertible_to<const S &, std::string_view>
    consteval FormatLocation(const S & format_str, std::source_location location = std::source_location::current()) :
        m_format(format_str), m_location(location) {}

    constexpr std::string_view getFormatString() const noexcept { return m_format.get(); }
    constexpr const std::source_location & getLocation() const noexcept { return m_location; }

    std::format_string<Args...> m_format;
    std::source_location m_location;
};

// Compiled-out levels skip source_location capture while preserving compile-time format checks.
template <Level L, typename... Args>
using ActiveFormatLocation = std::conditional_t<is_compiled_level(L), FormatLocation<Args...>, std::format_string<Args...>>;

} // namespace lcf::log
