#include <log/error.h>

#include "internal/BoundedWriter.h"
#include "platform/platform.h"

#include <share.h>
#include <windows.h>

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <new>
#include <string>

#ifndef ENABLE_VIRTUAL_TERMINAL_PROCESSING
#define ENABLE_VIRTUAL_TERMINAL_PROCESSING 0x0004
#endif

namespace lcf::log::platform {

namespace {

constexpr std::size_t k_env_buffer_capacity = 256u;
constexpr std::size_t k_stack_wide_capacity = 4096u;

struct EnvWideValue
{
    std::wstring_view m_text {};
    bool m_is_set = false;
};

HANDLE resolve_handle(ConsoleStream stream) noexcept;
template <std::size_t N>
EnvWideValue get_env_wide(const wchar_t * env_name_p, std::array<wchar_t, N> & buffer) noexcept;
bool is_win10_truecolor_build() noexcept;
void write_bytes_all(HANDLE handle, std::string_view utf8_bytes) noexcept;
void write_wide_all(HANDLE handle, std::wstring_view wide_text) noexcept;

} // namespace

ConsoleCapabilities probe_console(ConsoleStream stream) noexcept
{
    ConsoleCapabilities capabilities {};
    HANDLE handle = resolve_handle(stream);
    if (handle == INVALID_HANDLE_VALUE or handle == nullptr) { return capabilities; }
    DWORD original_mode = 0;
    if (GetFileType(handle) != FILE_TYPE_CHAR or not GetConsoleMode(handle, &original_mode)) { return capabilities; }
    capabilities.m_is_interactive = true;
    std::array<wchar_t, k_env_buffer_capacity> env_buffer {};
    if (get_env_wide(L"NO_COLOR", env_buffer).m_is_set or get_env_wide(L"TERM", env_buffer).m_text == L"dumb") { return capabilities; }
    if (not SetConsoleMode(handle, original_mode | ENABLE_VIRTUAL_TERMINAL_PROCESSING)) { return capabilities; }
    SetConsoleMode(handle, original_mode);
    capabilities.m_supports_ansi = true;
    const EnvWideValue colorterm = get_env_wide(L"COLORTERM", env_buffer);
    const bool has_truecolor_env = (colorterm.m_text == L"truecolor" or colorterm.m_text == L"24bit");
    capabilities.m_supports_truecolor = (has_truecolor_env or get_env_wide(L"WT_SESSION", env_buffer).m_is_set or is_win10_truecolor_build());
    return capabilities;
}

void write_console(ConsoleStream stream, std::string_view utf8_text, bool enable_vt) noexcept
{
    if (utf8_text.empty()) { return; }
    HANDLE handle = resolve_handle(stream);
    if (handle == INVALID_HANDLE_VALUE or handle == nullptr) { return; }
    DWORD original_mode = 0;
    const bool is_console = GetFileType(handle) == FILE_TYPE_CHAR and GetConsoleMode(handle, &original_mode);
    if (not is_console) { write_bytes_all(handle, utf8_text); return; }
    // WriteConsoleW bypasses legacy console codepage issues (e.g. CP936 GBK in PowerShell 5.1)
    // while processing ANSI/VT sequences natively when ENABLE_VIRTUAL_TERMINAL_PROCESSING is active.
    const bool mode_changed = enable_vt and ((original_mode & ENABLE_VIRTUAL_TERMINAL_PROCESSING) == 0);
    if (mode_changed) { SetConsoleMode(handle, original_mode | ENABLE_VIRTUAL_TERMINAL_PROCESSING); }
    std::array<wchar_t, k_stack_wide_capacity> stack_wide_buffer {};
    std::size_t offset = 0u;
    while (offset < utf8_text.size()) {
        std::size_t chunk_len = std::min(utf8_text.size() - offset, k_stack_wide_capacity);
        if (offset + chunk_len < utf8_text.size()) {
            const std::size_t trimmed_len = details::utf8_trimmed_length(utf8_text.substr(offset, chunk_len));
            if (trimmed_len > 0u) { chunk_len = trimmed_len; }
        }
        const std::string_view chunk = utf8_text.substr(offset, chunk_len);
        const int wide_length = MultiByteToWideChar(
            CP_UTF8, 0, chunk.data(), static_cast<int>(chunk.size()), stack_wide_buffer.data(), static_cast<int>(stack_wide_buffer.size()));
        if (wide_length > 0) {
            write_wide_all(handle, std::wstring_view {stack_wide_buffer.data(), static_cast<std::size_t>(wide_length)});
        } else {
            write_bytes_all(handle, chunk);
        }
        offset += chunk_len;
    }
    if (mode_changed) { SetConsoleMode(handle, original_mode); }
}

void flush_console(ConsoleStream stream) noexcept
{
    HANDLE handle = resolve_handle(stream);
    if (handle == INVALID_HANDLE_VALUE or handle == nullptr) { return; }
    // Only flush real disk files: FlushFileBuffers on a pipe blocks until the reader drains it.
    if (GetFileType(handle) == FILE_TYPE_DISK) { FlushFileBuffers(handle); }
}

std::uint64_t current_thread_id() noexcept
{
    return static_cast<std::uint64_t>(GetCurrentThreadId());
}

LocalDateTime to_local_time(std::chrono::system_clock::time_point timestamp) noexcept
{
    using namespace std::chrono;
    const auto millisecond_tp = floor<milliseconds>(timestamp);
    const auto second_tp = floor<seconds>(millisecond_tp);
    const std::time_t unix_time = system_clock::to_time_t(second_tp);
    std::tm local_tm {};
    localtime_s(&local_tm, &unix_time);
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

std::expected<std::FILE *, std::error_code> open_file_utf8(std::string_view utf8_path, bool truncate) noexcept
{
    try {
        std::u8string u8_path(utf8_path.size(), u8'\0');
        std::ranges::transform(utf8_path, u8_path.begin(), [](char ch) noexcept { return static_cast<char8_t>(static_cast<unsigned char>(ch)); });
        const std::filesystem::path fs_path {std::move(u8_path)};
        if (const std::filesystem::path parent_path = fs_path.parent_path(); not parent_path.empty()) {
            std::error_code ec;
            std::filesystem::create_directories(parent_path, ec);
            if (ec) { return std::unexpected(ec); }
        }
        // _wfsopen with _SH_DENYNO allows concurrent readers while the log file remains open.
        const wchar_t * open_mode_p = L"ab";
        if (truncate) { open_mode_p = L"wb"; }
        errno = 0;
        std::FILE * file_p = ::_wfsopen(fs_path.c_str(), open_mode_p, _SH_DENYNO);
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

namespace {

HANDLE resolve_handle(ConsoleStream stream) noexcept
{
    if (stream == ConsoleStream::eStderr) { return GetStdHandle(STD_ERROR_HANDLE); }
    return GetStdHandle(STD_OUTPUT_HANDLE);
}

template <std::size_t N>
EnvWideValue get_env_wide(const wchar_t * env_name_p, std::array<wchar_t, N> & buffer) noexcept
{
    const DWORD length = GetEnvironmentVariableW(env_name_p, buffer.data(), static_cast<DWORD>(buffer.size()));
    if (length == 0u) { return {}; }
    if (length < buffer.size()) { return {std::wstring_view {buffer.data(), static_cast<std::size_t>(length)}, true}; }
    return {{}, true};
}

bool is_win10_truecolor_build() noexcept
{
    HMODULE ntdll_module = GetModuleHandleW(L"ntdll.dll");
    if (not ntdll_module) { return false; }
    using RtlGetVersionFn = LONG(WINAPI *)(OSVERSIONINFOW *);
    auto rtl_get_version_f = reinterpret_cast<RtlGetVersionFn>(reinterpret_cast<void *>(GetProcAddress(ntdll_module, "RtlGetVersion")));
    if (not rtl_get_version_f) { return false; }
    OSVERSIONINFOW version_info {};
    version_info.dwOSVersionInfoSize = sizeof(version_info);
    if (rtl_get_version_f(&version_info) != 0) { return false; }
    // Windows 10 1703 (Build 14931) introduced native 24-bit TrueColor VT sequences.
    return (version_info.dwMajorVersion > 10) or (version_info.dwMajorVersion == 10 and version_info.dwBuildNumber >= 14931);
}

void write_bytes_all(HANDLE handle, std::string_view utf8_bytes) noexcept
{
    std::size_t offset = 0u;
    while (offset < utf8_bytes.size()) {
        const auto chunk_size = static_cast<DWORD>(std::min<std::size_t>(utf8_bytes.size() - offset, 16384u));
        DWORD bytes_written = 0;
        if (not WriteFile(handle, utf8_bytes.data() + offset, chunk_size, &bytes_written, nullptr) or bytes_written == 0) { break; }
        offset += bytes_written;
    }
}

void write_wide_all(HANDLE handle, std::wstring_view wide_text) noexcept
{
    std::size_t offset = 0u;
    while (offset < wide_text.size()) {
        const auto chunk_size = static_cast<DWORD>(std::min<std::size_t>(wide_text.size() - offset, 8192u));
        DWORD chars_written = 0;
        if (not WriteConsoleW(handle, wide_text.data() + offset, chunk_size, &chars_written, nullptr) or chars_written == 0) { break; }
        offset += chars_written;
    }
}

} // namespace

} // namespace lcf::log::platform
