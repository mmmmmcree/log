#include "platform/platform.h"
#include "platform/platform_posix_common.h"

#include <cstdint>
#include <pthread.h>
#include <sys/syscall.h>
#include <unistd.h>

namespace lcf::log::platform {

ConsoleCapabilities probe_console(ConsoleStream stream) noexcept
{
    std::string_view term {};
    ConsoleCapabilities caps = posix_details::probe_console_common(stream, term);
    if (not caps.m_supports_ansi or caps.m_supports_truecolor) { return caps; }

    // Linux / WSL / modern terminal emulators commonly support 24-bit SGR without setting COLORTERM.
    if (not posix_details::get_env_view("VTE_VERSION").empty()
        or not posix_details::get_env_view("KONSOLE_VERSION").empty()
        or posix_details::contains_ci(term, "256color")
        or posix_details::contains_ci(term, "xterm")) {
        caps.m_supports_truecolor = true;
    }
    return caps;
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
#if defined(SYS_gettid)
    const long tid = ::syscall(SYS_gettid);
    if (tid > 0) { return static_cast<std::uint64_t>(tid); }
#endif
    return static_cast<std::uint64_t>(reinterpret_cast<std::uintptr_t>(::pthread_self()));
}

LocalDateTime to_local_time(std::chrono::system_clock::time_point tp) noexcept
{
    return posix_details::to_local_time_common(tp);
}

} // namespace lcf::log::platform
