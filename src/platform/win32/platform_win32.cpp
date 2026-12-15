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

HANDLE resolve_handle(ConsoleStream stream) noexcept;
std::wstring get_env_wide(const wchar_t * env_name_p) noexcept;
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
    if (not get_env_wide(L"NO_COLOR").empty() or get_env_wide(L"TERM") == L"dumb") { return capabilities; }
    if (not SetConsoleMode(handle, original_mode | ENABLE_VIRTUAL_TERMINAL_PROCESSING)) { return capabilities; }
    SetConsoleMode(handle, original_mode);
    capabilities.m_supports_ansi = true;
    const std::wstring colorterm = get_env_wide(L"COLORTERM");
    capabilities.m_supports_truecolor = (colorterm == L"truecolor" or colorterm == L"24bit" or not get_env_wide(L"WT_SESSION").empty() or is_win10_truecolor_build());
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
    const int utf8_length = static_cast<int>(utf8_text.size());
    const int wide_length = MultiByteToWideChar(CP_UTF8, 0, utf8_text.data(), utf8_length, nullptr, 0);
    if (wide_length <= 0) { write_bytes_all(handle, utf8_text); return; }
    const bool mode_changed = enable_vt and ((original_mode & ENABLE_VIRTUAL_TERMINAL_PROCESSING) == 0);
    if (mode_changed) { SetConsoleMode(handle, original_mode | ENABLE_VIRTUAL_TERMINAL_PROCESSING); }
    constexpr int k_stack_wide_capacity = 4096;
    if (wide_length <= k_stack_wide_capacity) {
        std::array<wchar_t, k_stack_wide_capacity> stack_wide_buffer {};
        MultiByteToWideChar(CP_UTF8, 0, utf8_text.data(), utf8_length, stack_wide_buffer.data(), wide_length);
        write_wide_all(handle, std::wstring_view {stack_wide_buffer.data(), static_cast<std::size_t>(wide_length)});
    } else {
        std::wstring wide_buffer(static_cast<std::size_t>(wide_length), L'\0');
        MultiByteToWideChar(CP_UTF8, 0, utf8_text.data(), utf8_length, wide_buffer.data(), wide_length);
        write_wide_all(handle, wide_buffer);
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

namespace {

HANDLE resolve_handle(ConsoleStream stream) noexcept
{
    if (stream == ConsoleStream::eStderr) { return GetStdHandle(STD_ERROR_HANDLE); }
    return GetStdHandle(STD_OUTPUT_HANDLE);
}

std::wstring get_env_wide(const wchar_t * env_name_p) noexcept
{
    const DWORD length = GetEnvironmentVariableW(env_name_p, nullptr, 0);
    if (length <= 1) { return {}; }
    std::wstring value(length - 1, L'\0');
    GetEnvironmentVariableW(env_name_p, value.data(), length);
    return value;
}

bool is_win10_truecolor_build() noexcept
{
    HMODULE ntdll_module = GetModuleHandleW(L"ntdll.dll");
    if (not ntdll_module) { return false; }
    using RtlGetVersionFn = LONG(WINAPI *)(OSVERSIONINFOW *);
    auto rtl_get_version_fn = reinterpret_cast<RtlGetVersionFn>(reinterpret_cast<void *>(GetProcAddress(ntdll_module, "RtlGetVersion")));
    if (not rtl_get_version_fn) { return false; }
    OSVERSIONINFOW version_info {};
    version_info.dwOSVersionInfoSize = sizeof(version_info);
    if (rtl_get_version_fn(&version_info) != 0) { return false; }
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
