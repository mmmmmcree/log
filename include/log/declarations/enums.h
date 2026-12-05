#pragma once

#include <log/config/macros.h>

#include <cstddef>
#include <cstdint>
#include <string_view>

LCF_LOG_EXPORT
namespace lcf::log {

enum class Level : std::uint8_t
{
    eTrace = 0,
    eDebug = 1,
    eInfo = 2,
    eWarn = 3,
    eError = 4,
    eCritical = 5,
    eOff = 6,
};

enum class ColorMode : std::uint8_t
{
    eAuto = 0,
    eAlways = 1,
    eNever = 2,
};

enum class ConsoleTarget : std::uint8_t
{
    eStdout = 0,
    eStderr = 1,
};

enum class TextStyle : std::uint8_t
{
    eDefault = 0,
    eRainbow = 1,
    eAccent = 2,
};

enum class DispatchMode : std::uint8_t
{
    eSync = 0,
    eQueued = 1,
};

enum class OverflowPolicy : std::uint8_t
{
    eDropNewest = 0,
    eDropOldest = 1,
    eSyncFallback = 2,
};

enum class StepStatus : std::uint8_t
{
    eIdle = 0,
    eSucceeded = 1,
    eStopped = 2,
    eFailed = 3,
};

enum class SectionKind : std::uint8_t
{
    eTimestamp = 0,
    eThreadId = 1,
    eLoggerName = 2,
    eLevel = 3,
    eMessage = 4,
    eSourceLocation = 5,
    eLiteral = 6,
};

enum class SectionColorMode : std::uint8_t
{
    eAuto = 0,
    eTerminalDefault = 1,
    eSolid = 2,
    eGradient = 3,
    eLevelPalette = 4,
    eRainbow = 5,
    eAccent = 6,
};

inline constexpr std::size_t k_section_kind_count = 7;
inline constexpr Level k_compiled_min_level = static_cast<Level>(LCF_LOG_ACTIVE_LEVEL);

// Shorthand NTTP style tags: e.g. lcf::log::info<lcf::log::rainbow>(...)
inline constexpr TextStyle default_style = TextStyle::eDefault;
inline constexpr TextStyle rainbow = TextStyle::eRainbow;
inline constexpr TextStyle accent = TextStyle::eAccent;

constexpr bool is_compiled_level(Level level) noexcept
{
    return level >= k_compiled_min_level and k_compiled_min_level != Level::eOff;
}

constexpr std::size_t level_index(Level level) noexcept
{
    return static_cast<std::size_t>(level);
}

constexpr std::size_t section_index(SectionKind kind) noexcept
{
    return static_cast<std::size_t>(kind);
}

constexpr std::string_view level_name(Level level) noexcept
{
    switch (level) {
        case Level::eTrace:    { return "TRACE"; }
        case Level::eDebug:    { return "DEBUG"; }
        case Level::eInfo:     { return "INFO"; }
        case Level::eWarn:     { return "WARN"; }
        case Level::eError:    { return "ERROR"; }
        case Level::eCritical: { return "CRIT"; }
        case Level::eOff:      { return "OFF"; }
    }
    return "UNKNOWN";
}

constexpr std::string_view level_short_name(Level level) noexcept
{
    switch (level) {
        case Level::eTrace:    { return "TRC"; }
        case Level::eDebug:    { return "DBG"; }
        case Level::eInfo:     { return "INF"; }
        case Level::eWarn:     { return "WRN"; }
        case Level::eError:    { return "ERR"; }
        case Level::eCritical: { return "CRT"; }
        case Level::eOff:      { return "OFF"; }
    }
    return "???";
}

} // namespace lcf::log
