#pragma once

#include "platform/platform.h"

#include <cerrno>
#include <cstdlib>
#include <ctime>
#include <string_view>
#include <unistd.h>

namespace lcf::log::platform::posix_details {

inline int resolve_fd(ConsoleStream stream) noexcept
{
    return stream == ConsoleStream::eStderr ? STDERR_FILENO : STDOUT_FILENO;
}

inline std::string_view get_env_view(const char * name) noexcept
{
    const char * value_p = std::getenv(name);
    return value_p ? std::string_view {value_p} : std::string_view {};
}

inline bool contains_ci(std::string_view haystack, std::string_view needle) noexcept
{
    if (needle.empty() or haystack.size() < needle.size()) { return false; }
    const auto to_lower = [](char ch) noexcept -> char {
        return (ch >= 'A' and ch <= 'Z') ? static_cast<char>(ch - 'A' + 'a') : ch;
    };
    for (std::size_t i = 0; i + needle.size() <= haystack.size(); ++i) {
        bool match = true;
        for (std::size_t j = 0; j < needle.size(); ++j) {
            if (to_lower(haystack[i + j]) != to_lower(needle[j])) {
                match = false;
                break;
            }
        }
        if (match) { return true; }
    }
    return false;
}

inline ConsoleCapabilities probe_console_common(ConsoleStream stream, std::string_view & term_out) noexcept
{
    ConsoleCapabilities caps {};
    const int fd = resolve_fd(stream);
    if (::isatty(fd) != 1) { return caps; }
    caps.m_is_interactive = true;

    if (not get_env_view("NO_COLOR").empty()) { return caps; }

    term_out = get_env_view("TERM");
    if (term_out.empty() or term_out == "dumb") { return caps; }
    caps.m_supports_ansi = true;

    const std::string_view colorterm = get_env_view("COLORTERM");
    if (contains_ci(colorterm, "truecolor") or contains_ci(colorterm, "24bit")) {
        caps.m_supports_truecolor = true;
        return caps;
    }

    const std::string_view term_program = get_env_view("TERM_PROGRAM");
    if (term_program == "iTerm.app"
        or term_program == "WezTerm"
        or term_program == "vscode"
        or term_program == "WarpTerminal"
        or term_program == "ghostty"
        or term_program == "Hyper"
        or term_program == "Tabby"
        or term_program == "Rio") {
        caps.m_supports_truecolor = true;
        return caps;
    }

    if (not get_env_view("WT_SESSION").empty()
        or not get_env_view("KITTY_WINDOW_ID").empty()
        or not get_env_view("ALACRITTY_WINDOW_ID").empty()) {
        caps.m_supports_truecolor = true;
        return caps;
    }

    if (contains_ci(term_out, "direct")
        or contains_ci(term_out, "truecolor")
        or contains_ci(term_out, "kitty")
        or contains_ci(term_out, "alacritty")
        or contains_ci(term_out, "wezterm")
        or contains_ci(term_out, "ghostty")
        or contains_ci(term_out, "foot")) {
        caps.m_supports_truecolor = true;
    }

    return caps;
}

inline void write_console_common(ConsoleStream stream, std::string_view utf8_text) noexcept
{
    if (utf8_text.empty()) { return; }
    const int fd = resolve_fd(stream);
    std::size_t offset = 0;
    while (offset < utf8_text.size()) {
        const ssize_t written = ::write(fd, utf8_text.data() + offset, utf8_text.size() - offset);
        if (written > 0) {
            offset += static_cast<std::size_t>(written);
        } else if (written < 0 and errno == EINTR) {
            continue;
        } else {
            break;
        }
    }
}

inline LocalDateTime to_local_time_common(std::chrono::system_clock::time_point tp) noexcept
{
    using namespace std::chrono;
    const auto ms_tp = floor<milliseconds>(tp);
    const auto sec_tp = floor<seconds>(ms_tp);
    const int ms = static_cast<int>((ms_tp - sec_tp).count());

    const std::time_t tt = system_clock::to_time_t(sec_tp);
    std::tm tm_buf {};
    ::localtime_r(&tt, &tm_buf);

    return LocalDateTime {
        .m_year = tm_buf.tm_year + 1900,
        .m_month = tm_buf.tm_mon + 1,
        .m_day = tm_buf.tm_mday,
        .m_hour = tm_buf.tm_hour,
        .m_minute = tm_buf.tm_min,
        .m_second = tm_buf.tm_sec,
        .m_millisecond = ms,
    };
}

} // namespace lcf::log::platform::posix_details
