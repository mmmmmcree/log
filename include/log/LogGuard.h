#pragma once

#include <log/config/macros.h>
#include <log/export.h>

#include <cstdint>
#include <expected>
#include <system_error>
#include <utility>

LCF_LOG_EXPORT
namespace lcf::log {

class LogOptions;

// Move-only RAII scope guard returned by configure().
// Shuts down the global logger on scope exit unless disarmed or superseded by a newer configure().
class LogGuard
{
    friend LCF_LOG_API std::expected<LogGuard, std::error_code> configure(const LogOptions & options) noexcept;
public:
    ~LogGuard() noexcept { if (m_generation != 0u) { this->reset(); } }
    constexpr LogGuard() noexcept = default;
    LogGuard(const LogGuard &) = delete;
    LogGuard & operator=(const LogGuard &) = delete;
    constexpr LogGuard(LogGuard && other) noexcept :
        m_generation(std::exchange(other.m_generation, 0u)) {}
    LogGuard & operator=(LogGuard && other) noexcept
    {
        if (this == &other) { return *this; }
        if (m_generation != 0u) { this->reset(); }
        m_generation = std::exchange(other.m_generation, 0u);
        return *this;
    }
    constexpr explicit operator bool() const noexcept { return m_generation != 0u; }
    constexpr bool operator==(const LogGuard &) const noexcept = default;
public:
    LCF_LOG_API void reset() noexcept;
    constexpr void disarm() noexcept { m_generation = 0u; }
    constexpr void swap(LogGuard & other) noexcept { std::swap(m_generation, other.m_generation); }
    friend constexpr void swap(LogGuard & lhs, LogGuard & rhs) noexcept { lhs.swap(rhs); }
private:
    constexpr explicit LogGuard(std::uint64_t generation) noexcept : m_generation(generation) {}
private:
    std::uint64_t m_generation = 0u;
};

static_assert(sizeof(LogGuard) == sizeof(std::uint64_t));

} // namespace lcf::log
