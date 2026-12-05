#pragma once

#include "platform/platform.h"

#include <algorithm>
#include <array>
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

// ASCII bit-hack: setting bit 5 (0x20) folds 'A'..'Z' into 'a'..'z' using a single unsigned range test.
constexpr char ascii_lower(char ch) noexcept
{
    const auto u = static_cast<unsigned char>(ch);
    return static_cast<char>(u | (static_cast<unsigned char>(u - 'A') <= 25u ? 0x20u : 0u));
}

inline bool contains_ci(std::string_view haystack, std::string_view needle) noexcept
{
    if (needle.empty() or haystack.size() < needle.size()) { return false; }
    for (std::size_t i = 0; i + needle.size() <= haystack.size(); ++i) {
        bool match = true;
        for (std::size_t j = 0; j < needle.size(); ++j) {
            if (ascii_lower(haystack[i + j]) != ascii_lower(needle[j])) { match = false; break; }
        }
        if (match) { return true; }
    }
    return false;
}

inline ConsoleCapabilities probe_console_common(ConsoleStream stream, std::string_view & term_out) noexcept
{
    ConsoleCapabilities caps {};
    if (::isatty(resolve_fd(stream)) != 1) { return caps; }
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
    constexpr std::array<std::string_view, 8> k_truecolor_programs {"iTerm.app", "WezTerm", "vscode", "WarpTerminal", "ghostty", "Hyper", "Tabby", "Rio"};
    constexpr std::array<const char *, 3> k_truecolor_envs {"WT_SESSION", "KITTY_WINDOW_ID", "ALACRITTY_WINDOW_ID"};
    constexpr std::array<std::string_view, 7> k_truecolor_terms {"direct", "truecolor", "kitty", "alacritty", "wezterm", "ghostty", "foot"};
    const std::string_view term_program = get_env_view("TERM_PROGRAM");
    const bool matched_program = std::ranges::find(k_truecolor_programs, term_program) != k_truecolor_programs.end();
    const bool matched_env = std::ranges::any_of(k_truecolor_envs, [](const char * name) noexcept { return not get_env_view(name).empty(); });
    const bool matched_term = std::ranges::any_of(k_truecolor_terms, [term_out](std::string_view tag) noexcept { return contains_ci(term_out, tag); });
    caps.m_supports_truecolor = matched_program or matched_env or matched_term;
    return caps;
}

inline void write_console_common(ConsoleStream stream, std::string_view utf8_text) noexcept
{
    if (utf8_text.empty()) { return; }
    const int fd = resolve_fd(stream);
    std::size_t offset = 0;
    while (offset < utf8_text.size()) {
        const ssize_t written = ::write(fd, utf8_text.data() + offset, utf8_text.size() - offset);
        if (written > 0) { offset += static_cast<std::size_t>(written); }
        else if (written < 0 and errno == EINTR) { continue; }
        else { break; }
    }
}

inline LocalDateTime to_local_time_common(std::chrono::system_clock::time_point tp) noexcept
{
    using namespace std::chrono;
    const auto ms_tp = floor<milliseconds>(tp);
    const auto sec_tp = floor<seconds>(ms_tp);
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
        .m_millisecond = static_cast<int>((ms_tp - sec_tp).count()),
    };
}

} // namespace lcf::log::platform::posix_details
