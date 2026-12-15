#pragma once

#include <log/config/macros.h>

#include <cstddef>
#include <type_traits>
#include <utility>

LCF_LOG_EXPORT
namespace lcf::log {

template <typename Handle>
struct DefaultUniqueHandleTraits
{
    static constexpr Handle invalid() noexcept { return Handle {}; }
    static constexpr bool isValid(const Handle & handle) noexcept { return static_cast<bool>(handle); }
};

// Zero-overhead RAII owner for OS/C handles (e.g. std::FILE *, file descriptors) parameterized by static closer traits.
template <typename Handle, typename Traits>
class UniqueHandle
{
public:
    using handle_type = Handle;
    using traits_type = Traits;
public:
    constexpr ~UniqueHandle() noexcept { this->reset(); }
    constexpr UniqueHandle() noexcept = default;
    constexpr UniqueHandle(std::nullptr_t) noexcept
    requires std::is_pointer_v<Handle> {}
    constexpr explicit UniqueHandle(Handle handle) noexcept : m_handle(handle) {}
    UniqueHandle(const UniqueHandle &) = delete;
    UniqueHandle & operator=(const UniqueHandle &) = delete;
    constexpr UniqueHandle(UniqueHandle && other) noexcept :
        m_handle(std::exchange(other.m_handle, Traits::invalid())) {}
    constexpr UniqueHandle & operator=(UniqueHandle && other) noexcept
    {
        if (this == &other) { return *this; }
        this->reset(other.release());
        return *this;
    }
    constexpr UniqueHandle & operator=(std::nullptr_t) noexcept
    requires std::is_pointer_v<Handle>
    {
        this->reset();
        return *this;
    }
    constexpr explicit operator bool() const noexcept { return Traits::isValid(m_handle); }
    constexpr bool operator==(const UniqueHandle &) const noexcept = default;
    constexpr bool operator==(std::nullptr_t) const noexcept
    requires std::is_pointer_v<Handle>
    { return not Traits::isValid(m_handle); }
public:
    constexpr Handle get() const noexcept { return m_handle; }
    constexpr Handle operator->() const noexcept
    requires std::is_pointer_v<Handle>
    { return m_handle; }
    constexpr decltype(auto) operator*() const noexcept
    requires std::is_pointer_v<Handle> and (not std::is_void_v<std::remove_pointer_t<Handle>>)
    { return *m_handle; }
    [[nodiscard]] constexpr Handle release() noexcept { return std::exchange(m_handle, Traits::invalid()); }
    constexpr void reset(Handle next_handle = Traits::invalid()) noexcept
    {
        const Handle old_handle = std::exchange(m_handle, next_handle);
        if (Traits::isValid(old_handle) and old_handle != next_handle) { Traits::close(old_handle); }
    }
    constexpr void swap(UniqueHandle & other) noexcept { std::swap(m_handle, other.m_handle); }
public:
    friend constexpr void swap(UniqueHandle & lhs, UniqueHandle & rhs) noexcept { lhs.swap(rhs); }
private:
    Handle m_handle = Traits::invalid();
};

} // namespace lcf::log
