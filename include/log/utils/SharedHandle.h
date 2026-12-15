#pragma once

#include <log/config/macros.h>

#include <cstddef>
#include <utility>

LCF_LOG_EXPORT
namespace lcf::log {

template <typename T>
struct SharedHandleTraits
{
    static void addRef(T * object_p) noexcept { object_p->addRef(); }
    static void release(T * object_p) noexcept { object_p->release(); }
};

// Lightweight 8-byte intrusive reference-counted handle; supports incomplete Pimpl types via SharedHandleTraits<T>.
template <typename T, typename Traits = SharedHandleTraits<T>>
class SharedHandle
{
public:
    using element_type = T;
    using traits_type = Traits;
public:
    [[nodiscard]] static constexpr SharedHandle adopt(T * object_p) noexcept { return SharedHandle {object_p}; }
    [[nodiscard]] static SharedHandle retain(T * object_p) noexcept
    {
        if (object_p) { Traits::addRef(object_p); }
        return SharedHandle {object_p};
    }
public:
    constexpr ~SharedHandle() noexcept { this->reset(); }
    constexpr SharedHandle() noexcept = default;
    constexpr SharedHandle(std::nullptr_t) noexcept {}
    SharedHandle(const SharedHandle & other) noexcept : m_object_p(other.m_object_p)
    {
        if (m_object_p) { Traits::addRef(m_object_p); }
    }
    constexpr SharedHandle(SharedHandle && other) noexcept : m_object_p(std::exchange(other.m_object_p, nullptr)) {}
    SharedHandle & operator=(const SharedHandle & other) noexcept
    {
        if (m_object_p == other.m_object_p) { return *this; }
        if (other.m_object_p) { Traits::addRef(other.m_object_p); }
        if (T * old_object_p = std::exchange(m_object_p, other.m_object_p)) { Traits::release(old_object_p); }
        return *this;
    }
    constexpr SharedHandle & operator=(SharedHandle && other) noexcept
    {
        if (this == &other) { return *this; }
        if (T * old_object_p = std::exchange(m_object_p, std::exchange(other.m_object_p, nullptr))) { Traits::release(old_object_p); }
        return *this;
    }
    constexpr SharedHandle & operator=(std::nullptr_t) noexcept
    {
        this->reset();
        return *this;
    }
    constexpr explicit operator bool() const noexcept { return m_object_p != nullptr; }
    constexpr bool operator==(const SharedHandle &) const noexcept = default;
    constexpr bool operator==(std::nullptr_t) const noexcept { return m_object_p == nullptr; }
public:
    constexpr T * get() const noexcept { return m_object_p; }
    constexpr T & operator*() const noexcept { return *m_object_p; }
    constexpr T * operator->() const noexcept { return m_object_p; }
    [[nodiscard]] constexpr T * detach() noexcept { return std::exchange(m_object_p, nullptr); }
    constexpr void reset() noexcept
    {
        if (T * old_object_p = std::exchange(m_object_p, nullptr)) { Traits::release(old_object_p); }
    }
    constexpr void swap(SharedHandle & other) noexcept { std::swap(m_object_p, other.m_object_p); }
public:
    friend constexpr void swap(SharedHandle & lhs, SharedHandle & rhs) noexcept { lhs.swap(rhs); }
private:
    explicit constexpr SharedHandle(T * object_p) noexcept : m_object_p(object_p) {}
private:
    T * m_object_p = nullptr;
};

} // namespace lcf::log
