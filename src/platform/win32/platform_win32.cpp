#include "platform/platform.h"

#include <windows.h>

#include <algorithm>
#include <array>
#include <ctime>
#include <string>

#ifndef ENABLE_VIRTUAL_TERMINAL_PROCESSING
#define ENABLE_VIRTUAL_TERMINAL_PROCESSING 0x0004
#endif

namespace lcf::log::platform {

namespace {

[[nodiscard]] HANDLE resolve_handle(ConsoleStream stream) noexcept;
[[nodiscard]] std::wstring get_env_wide(const wchar_t * name) noexcept;
[[nodiscard]] bool is_win10_truecolor_build() noexcept;
void write_bytes_all(HANDLE handle, std::string_view data) noexcept;
void write_wide_all(HANDLE handle, std::wstring_view data) noexcept;

} // namespace

ConsoleCapabilities probe_console(ConsoleStream stream) noexcept
{
    ConsoleCapabilities caps {};
    HANDLE handle = resolve_handle(stream);
    if (handle == INVALID_HANDLE_VALUE or handle == nullptr) { return caps; }
    DWORD orig_mode = 0;
    if (GetFileType(handle) != FILE_TYPE_CHAR or not GetConsoleMode(handle, &orig_mode)) { return caps; }
    caps.m_is_interactive = true;
    if (not get_env_wide(L"NO_COLOR").empty() or get_env_wide(L"TERM") == L"dumb") { return caps; }
    if (not SetConsoleMode(handle, orig_mode | ENABLE_VIRTUAL_TERMINAL_PROCESSING)) { return caps; }
    SetConsoleMode(handle, orig_mode);
    caps.m_supports_ansi = true;
    const std::wstring colorterm = get_env_wide(L"COLORTERM");
    caps.m_supports_truecolor = (colorterm == L"truecolor" or colorterm == L"24bit" or not get_env_wide(L"WT_SESSION").empty() or is_win10_truecolor_build());
    return caps;
}

void write_console(ConsoleStream stream, std::string_view utf8_text, bool enable_vt) noexcept
{
    if (utf8_text.empty()) { return; }
    HANDLE handle = resolve_handle(stream);
    if (handle == INVALID_HANDLE_VALUE or handle == nullptr) { return; }
    DWORD orig_mode = 0;
    const bool is_console = GetFileType(handle) == FILE_TYPE_CHAR and GetConsoleMode(handle, &orig_mode);
    if (not is_console) { write_bytes_all(handle, utf8_text); return; }
    // WriteConsoleW bypasses legacy console codepage issues (e.g. CP936 GBK in PowerShell 5.1)
    // while processing ANSI/VT sequences natively when ENABLE_VIRTUAL_TERMINAL_PROCESSING is active.
    const int utf8_len = static_cast<int>(utf8_text.size());
    const int wide_len = MultiByteToWideChar(CP_UTF8, 0, utf8_text.data(), utf8_len, nullptr, 0);
    if (wide_len <= 0) { write_bytes_all(handle, utf8_text); return; }
    const bool mode_changed = enable_vt and ((orig_mode & ENABLE_VIRTUAL_TERMINAL_PROCESSING) == 0);
    if (mode_changed) { SetConsoleMode(handle, orig_mode | ENABLE_VIRTUAL_TERMINAL_PROCESSING); }
    constexpr int k_stack_wide_cap = 4096;
    if (wide_len <= k_stack_wide_cap) {
        std::array<wchar_t, k_stack_wide_cap> stack_wide {};
        MultiByteToWideChar(CP_UTF8, 0, utf8_text.data(), utf8_len, stack_wide.data(), wide_len);
        write_wide_all(handle, std::wstring_view {stack_wide.data(), static_cast<std::size_t>(wide_len)});
    } else {
        std::wstring wide_buf(static_cast<std::size_t>(wide_len), L'\0');
        MultiByteToWideChar(CP_UTF8, 0, utf8_text.data(), utf8_len, wide_buf.data(), wide_len);
        write_wide_all(handle, wide_buf);
    }
    if (mode_changed) { SetConsoleMode(handle, orig_mode); }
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

LocalDateTime to_local_time(std::chrono::system_clock::time_point tp) noexcept
{
    using namespace std::chrono;
    const auto ms_tp = floor<milliseconds>(tp);
    const auto sec_tp = floor<seconds>(ms_tp);
    const std::time_t tt = system_clock::to_time_t(sec_tp);
    std::tm tm_buf {};
    localtime_s(&tm_buf, &tt);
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

namespace {

HANDLE resolve_handle(ConsoleStream stream) noexcept
{
    return GetStdHandle(stream == ConsoleStream::eStderr ? STD_ERROR_HANDLE : STD_OUTPUT_HANDLE);
}

std::wstring get_env_wide(const wchar_t * name) noexcept
{
    const DWORD len = GetEnvironmentVariableW(name, nullptr, 0);
    if (len <= 1) { return {}; }
    std::wstring value(len - 1, L'\0');
    GetEnvironmentVariableW(name, value.data(), len);
    return value;
}

bool is_win10_truecolor_build() noexcept
{
    HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
    if (not ntdll) { return false; }
    using RtlGetVersionFn = LONG(WINAPI *)(OSVERSIONINFOW *);
    auto fn = reinterpret_cast<RtlGetVersionFn>(reinterpret_cast<void *>(GetProcAddress(ntdll, "RtlGetVersion")));
    if (not fn) { return false; }
    OSVERSIONINFOW info {};
    info.dwOSVersionInfoSize = sizeof(info);
    if (fn(&info) != 0) { return false; }
    // Windows 10 1703 (Build 14931) introduced native 24-bit TrueColor VT sequences.
    return (info.dwMajorVersion > 10) or (info.dwMajorVersion == 10 and info.dwBuildNumber >= 14931);
}

void write_bytes_all(HANDLE handle, std::string_view data) noexcept
{
    std::size_t offset = 0;
    while (offset < data.size()) {
        const auto chunk = static_cast<DWORD>(std::min<std::size_t>(data.size() - offset, 16384));
        DWORD written = 0;
        if (not WriteFile(handle, data.data() + offset, chunk, &written, nullptr) or written == 0) { break; }
        offset += written;
    }
}

void write_wide_all(HANDLE handle, std::wstring_view data) noexcept
{
    std::size_t offset = 0;
    while (offset < data.size()) {
        const auto chunk = static_cast<DWORD>(std::min<std::size_t>(data.size() - offset, 8192));
        DWORD written = 0;
        if (not WriteConsoleW(handle, data.data() + offset, chunk, &written, nullptr) or written == 0) { break; }
        offset += written;
    }
}

} // namespace

} // namespace lcf::log::platform
