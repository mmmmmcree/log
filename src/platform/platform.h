#pragma once

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <expected>
#include <string_view>
#include <system_error>

namespace lcf::log::platform {

enum class ConsoleStream : std::uint8_t
{
    eStdout = 0,
    eStderr = 1,
};

struct ConsoleCapabilities
{
    bool m_is_interactive = false;
    bool m_supports_ansi = false;
    bool m_supports_truecolor = false;
};

struct LocalDateTime
{
    int m_year = 1970;
    int m_month = 1;
    int m_day = 1;
    int m_hour = 0;
    int m_minute = 0;
    int m_second = 0;
    int m_millisecond = 0;
};

ConsoleCapabilities probe_console(ConsoleStream stream) noexcept;
void write_console(ConsoleStream stream, std::string_view utf8_text, bool enable_vt) noexcept;
void flush_console(ConsoleStream stream) noexcept;
std::uint64_t current_thread_id() noexcept;
LocalDateTime to_local_time(std::chrono::system_clock::time_point timestamp) noexcept;
std::expected<std::FILE *, std::error_code> open_file_utf8(std::string_view utf8_path, bool truncate) noexcept;

} // namespace lcf::log::platform
