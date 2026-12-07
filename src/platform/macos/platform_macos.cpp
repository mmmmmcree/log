#include "platform/platform.h"
#include "platform/platform_posix_common.h"

#include <cstdint>
#include <pthread.h>

namespace lcf::log::platform {

ConsoleCapabilities probe_console(ConsoleStream stream) noexcept
{
    std::string_view term {};
    // Keep auto-detection conservative on macOS: Terminal.app advertises xterm-256color
    // without 24-bit TrueColor, while iTerm2/WezTerm/VS Code/Warp/Ghostty are matched in common.
    return posix_details::probe_console_common(stream, term);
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
    std::uint64_t tid = 0;
    if (::pthread_threadid_np(nullptr, &tid) == 0) { return tid; }
    return static_cast<std::uint64_t>(reinterpret_cast<std::uintptr_t>(::pthread_self()));
}

LocalDateTime to_local_time(std::chrono::system_clock::time_point tp) noexcept
{
    return posix_details::to_local_time_common(tp);
}

} // namespace lcf::log::platform
