#include "platform/platform.h"
#include "platform/platform_posix_common.h"

#include <cstdint>
#include <pthread.h>

namespace lcf::log::platform {

ConsoleCapabilities probe_console(ConsoleStream stream) noexcept
{
    // Keep auto-detection conservative on macOS: Terminal.app advertises xterm-256color
    // without 24-bit TrueColor, while iTerm2/WezTerm/VS Code/Warp/Ghostty are matched in common.
    return posix_details::probe_console_common(stream).m_capabilities;
}

void write_console(ConsoleStream stream, std::string_view utf8_text, bool) noexcept
{
    posix_details::write_console_common(stream, utf8_text);
}

void flush_console(ConsoleStream) noexcept
{
    // Raw POSIX file descriptor writes bypass userspace buffering.
}

std::uint64_t current_thread_id() noexcept
{
    std::uint64_t thread_id = 0u;
    if (::pthread_threadid_np(nullptr, &thread_id) == 0) { return thread_id; }
    return static_cast<std::uint64_t>(reinterpret_cast<std::uintptr_t>(::pthread_self()));
}

LocalDateTime to_local_time(std::chrono::system_clock::time_point timestamp) noexcept
{
    return posix_details::to_local_time_common(timestamp);
}

std::expected<std::FILE *, std::error_code> open_file_utf8(std::string_view utf8_path, bool truncate) noexcept
{
    return posix_details::open_file_utf8_common(utf8_path, truncate);
}

} // namespace lcf::log::platform
