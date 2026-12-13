#pragma once

#include <log/config/macros.h>

#include <cstddef>
#include <utility>

LCF_LOG_EXPORT
namespace lcf::log {

template <typename T>
struct SharedHandleTraits
{
    static void addRef(T * ptr) noexcept { ptr->addRef(); }
    static void release(T * ptr) noexcept { ptr->release(); }
};

// Lightweight 8-byte intrusive reference-counted handle; supports incomplete Pimpl types via SharedHandleTraits<T>.
template <typename T, typename Traits = SharedHandleTraits<T>>
class SharedHandle
{
public:
    using element_type = T;
    using traits_type = Traits;
public:
    [[nodiscard]] static constexpr SharedHandle adopt(T * ptr) noexcept { return SharedHandle {ptr}; }
    [[nodiscard]] static SharedHandle retain(T * ptr) noexcept
    {
        if (ptr) { Traits::addRef(ptr); }
        return SharedHandle {ptr};
    }
public:
    ~SharedHandle() noexcept { this->reset(); }
    constexpr SharedHandle() noexcept = default;
    constexpr SharedHandle(std::nullptr_t) noexcept {}
    SharedHandle(const SharedHandle & other) noexcept : m_ptr(other.m_ptr)
    {
        if (m_ptr) { Traits::addRef(m_ptr); }
    }
    constexpr SharedHandle(SharedHandle && other) noexcept : m_ptr(std::exchange(other.m_ptr, nullptr)) {}
    SharedHandle & operator=(const SharedHandle & other) noexcept
    {
        if (m_ptr == other.m_ptr) { return *this; }
        if (other.m_ptr) { Traits::addRef(other.m_ptr); }
        if (T * old_p = std::exchange(m_ptr, other.m_ptr)) { Traits::release(old_p); }
        return *this;
    }
    SharedHandle & operator=(SharedHandle && other) noexcept
    {
        if (this == &other) { return *this; }
        if (T * old_p = std::exchange(m_ptr, std::exchange(other.m_ptr, nullptr))) { Traits::release(old_p); }
        return *this;
    }
    SharedHandle & operator=(std::nullptr_t) noexcept
    {
        this->reset();
        return *this;
    }
public:
    constexpr T * get() const noexcept { return m_ptr; }
    constexpr T & operator*() const noexcept { return *m_ptr; }
    constexpr T * operator->() const noexcept { return m_ptr; }
    constexpr explicit operator bool() const noexcept { return m_ptr != nullptr; }
    constexpr bool operator==(const SharedHandle &) const noexcept = default;
    constexpr bool operator==(std::nullptr_t) const noexcept { return m_ptr == nullptr; }
    [[nodiscard]] constexpr T * detach() noexcept { return std::exchange(m_ptr, nullptr); }
    void reset() noexcept
    {
        if (T * old_p = std::exchange(m_ptr, nullptr)) { Traits::release(old_p); }
    }
    void swap(SharedHandle & other) noexcept { std::swap(m_ptr, other.m_ptr); }
    friend void swap(SharedHandle & lhs, SharedHandle & rhs) noexcept { lhs.swap(rhs); }
private:
    explicit constexpr SharedHandle(T * ptr) noexcept : m_ptr(ptr) {}
private:
    T * m_ptr = nullptr;
};

} // namespace lcf::log
