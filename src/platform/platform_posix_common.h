#pragma once

#include <log/error.h>

#include "platform/platform.h"

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <new>
#include <string>
#include <string_view>
#include <unistd.h>

namespace lcf::log::platform::posix_details {

namespace stdr = std::ranges;

struct ConsoleProbeResult
{
    ConsoleCapabilities m_capabilities {};
    std::string_view m_term {};
};

constexpr int resolve_fd(ConsoleStream stream) noexcept
{
    if (stream == ConsoleStream::eStderr) { return STDERR_FILENO; }
    return STDOUT_FILENO;
}

inline std::string_view get_env_view(const char * env_name_p) noexcept
{
    if (const char * value_p = std::getenv(env_name_p)) { return value_p; }
    return {};
}

// ASCII bit-hack: setting bit 5 (0x20) folds 'A'..'Z' into 'a'..'z' using a single unsigned range test.
constexpr char ascii_lower(char ch) noexcept
{
    auto byte = static_cast<unsigned char>(ch);
    if (static_cast<unsigned char>(byte - 'A') <= 25u) { byte |= 0x20u; }
    return static_cast<char>(byte);
}

constexpr bool contains_ci(std::string_view haystack, std::string_view needle) noexcept
{
    return not needle.empty() and not stdr::search(haystack, needle, {}, ascii_lower, ascii_lower).empty();
}

inline ConsoleProbeResult probe_console_common(ConsoleStream stream) noexcept
{
    ConsoleProbeResult result {};
    if (::isatty(resolve_fd(stream)) != 1) { return result; }
    result.m_capabilities.m_is_interactive = true;
    if (not get_env_view("NO_COLOR").empty()) { return result; }
    result.m_term = get_env_view("TERM");
    if (result.m_term.empty() or result.m_term == "dumb") { return result; }
    result.m_capabilities.m_supports_ansi = true;
    const std::string_view colorterm = get_env_view("COLORTERM");
    if (contains_ci(colorterm, "truecolor") or contains_ci(colorterm, "24bit")) {
        result.m_capabilities.m_supports_truecolor = true;
        return result;
    }
    constexpr std::array<std::string_view, 8> k_truecolor_programs {"iTerm.app", "WezTerm", "vscode", "WarpTerminal", "ghostty", "Hyper", "Tabby", "Rio"};
    constexpr std::array<const char *, 3> k_truecolor_envs {"WT_SESSION", "KITTY_WINDOW_ID", "ALACRITTY_WINDOW_ID"};
    constexpr std::array<std::string_view, 7> k_truecolor_terms {"direct", "truecolor", "kitty", "alacritty", "wezterm", "ghostty", "foot"};
    const std::string_view term_program = get_env_view("TERM_PROGRAM");
    const bool matched_program = stdr::contains(k_truecolor_programs, term_program);
    const bool matched_env = stdr::any_of(k_truecolor_envs, [](const char * env_name_p) noexcept { return not get_env_view(env_name_p).empty(); });
    const bool matched_term = stdr::any_of(k_truecolor_terms, [term = result.m_term](std::string_view term_tag) noexcept { return contains_ci(term, term_tag); });
    result.m_capabilities.m_supports_truecolor = matched_program or matched_env or matched_term;
    return result;
}

inline void write_console_common(ConsoleStream stream, std::string_view utf8_text) noexcept
{
    if (utf8_text.empty()) { return; }
    const int fd = resolve_fd(stream);
    std::size_t offset = 0u;
    while (offset < utf8_text.size()) {
        const ssize_t bytes_written = ::write(fd, utf8_text.data() + offset, utf8_text.size() - offset);
        if (bytes_written > 0) { offset += static_cast<std::size_t>(bytes_written); }
        else if (bytes_written < 0 and errno == EINTR) { continue; }
        else { break; }
    }
}

inline LocalDateTime to_local_time_common(std::chrono::system_clock::time_point timestamp) noexcept
{
    using namespace std::chrono;
    const auto millisecond_tp = floor<milliseconds>(timestamp);
    const auto second_tp = floor<seconds>(millisecond_tp);
    const std::time_t unix_time = system_clock::to_time_t(second_tp);
    std::tm local_tm {};
    ::localtime_r(&unix_time, &local_tm);
    return LocalDateTime {
        .m_year = local_tm.tm_year + 1900,
        .m_month = local_tm.tm_mon + 1,
        .m_day = local_tm.tm_mday,
        .m_hour = local_tm.tm_hour,
        .m_minute = local_tm.tm_min,
        .m_second = local_tm.tm_sec,
        .m_millisecond = static_cast<int>((millisecond_tp - second_tp).count()),
    };
}

inline std::expected<std::FILE *, std::error_code> open_file_utf8_common(std::string_view utf8_path, bool truncate) noexcept
{
    try {
        std::u8string u8_path(utf8_path.size(), u8'\0');
        stdr::transform(utf8_path, u8_path.begin(), [](char ch) noexcept { return static_cast<char8_t>(static_cast<unsigned char>(ch)); });
        const std::filesystem::path fs_path {std::move(u8_path)};
        if (const std::filesystem::path parent_path = fs_path.parent_path(); not parent_path.empty()) {
            std::error_code ec;
            std::filesystem::create_directories(parent_path, ec);
            if (ec) { return std::unexpected(ec); }
        }
        const char * open_mode_p = "ab";
        if (truncate) { open_mode_p = "wb"; }
        errno = 0;
        std::FILE * file_p = std::fopen(fs_path.c_str(), open_mode_p);
        if (file_p == nullptr) {
            if (const int open_errno = errno; open_errno != 0) {
                return std::unexpected(std::error_code {open_errno, std::generic_category()});
            }
            return std::unexpected(make_error_code(errc::file_open_failed));
        }
        return file_p;
    } catch (const std::bad_alloc &) {
        return std::unexpected(make_error_code(errc::out_of_memory));
    } catch (...) {
        return std::unexpected(make_error_code(errc::unexpected_exception));
    }
}

} // namespace lcf::log::platform::posix_details
