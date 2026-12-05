#pragma once

#include <log/config/macros.h>
#include <log/declarations/concepts.h>
#include <log/declarations/enums.h>
#include <log/declarations/structs.h>

#include <concepts>
#include <cstddef>
#include <memory>
#include <memory_resource>
#include <type_traits>
#include <utility>

LCF_LOG_EXPORT
namespace lcf::log {

// Type-erased, shared-ownership sink handle backed by any sink_c type without virtual inheritance.
class AnySink
{
public:
    struct VTable
    {
        void (*m_write_f)(void *, const Record &);
        void (*m_flush_f)(void *);
        bool (*m_should_log_f)(const void *, Level) noexcept;
    };
public:
    ~AnySink() noexcept = default;
    AnySink() noexcept = default;
    AnySink(std::nullptr_t) noexcept {}
    AnySink(const AnySink &) noexcept = default;
    AnySink(AnySink &&) noexcept = default;
    AnySink & operator=(const AnySink &) noexcept = default;
    AnySink & operator=(AnySink &&) noexcept = default;

    // Zero-allocation adoption for PIMPL sink handles exposing toAnySink() (ConsoleSink, FileSink, CallbackSink).
    template <typename Handle>
    requires (not std::same_as<std::remove_cvref_t<Handle>, AnySink>)
        and requires(const Handle & h) { { h.toAnySink() } noexcept -> std::same_as<AnySink>; }
    AnySink(const Handle & handle) noexcept : AnySink(handle.toAnySink()) {}

    // Zero-allocation adoption for an existing std::shared_ptr<T> satisfying sink_c.
    template <sink_c T>
    AnySink(std::shared_ptr<T> sink_sp) noexcept :
        m_storage_sp(std::move(sink_sp)),
        m_vtable_p(m_storage_sp ? &vtable_for<T>() : nullptr) {}

    // Owning type erasure for any custom value type satisfying sink_c (optionally PMR-backed).
    template <typename T>
    requires sink_c<std::remove_cvref_t<T>>
        and (not std::same_as<std::remove_cvref_t<T>, AnySink>)
        and (not requires(const std::remove_cvref_t<T> & h) { { h.toAnySink() } noexcept -> std::same_as<AnySink>; })
    AnySink(T && sink, std::pmr::memory_resource * resource_p = nullptr)
    {
        using SinkT = std::remove_cvref_t<T>;
        auto & res = resource_p ? *resource_p : *std::pmr::get_default_resource();
        std::pmr::polymorphic_allocator<SinkT> alloc {&res};
        m_storage_sp = std::allocate_shared<SinkT>(alloc, std::forward<T>(sink));
        m_vtable_p = &vtable_for<SinkT>();
    }
public:
    template <sink_c T>
    static AnySink from_shared(std::shared_ptr<T> sink_sp) noexcept
    {
        return AnySink {std::move(sink_sp)};
    }
public:
    explicit operator bool() const noexcept { return m_storage_sp != nullptr and m_vtable_p != nullptr; }
    void write(const Record & record) const { if (m_vtable_p) { m_vtable_p->m_write_f(m_storage_sp.get(), record); } }
    void flush() const { if (m_vtable_p) { m_vtable_p->m_flush_f(m_storage_sp.get()); } }
    bool shouldLog(Level level) const noexcept { return m_vtable_p ? m_vtable_p->m_should_log_f(m_storage_sp.get(), level) : false; }
private:
    template <sink_c T>
    static const VTable & vtable_for() noexcept
    {
        static constexpr VTable k_vtable {
            .m_write_f = [](void * p, const Record & record) { static_cast<T *>(p)->write(record); },
            .m_flush_f = [](void * p) { static_cast<T *>(p)->flush(); },
            .m_should_log_f = [](const void * p, Level level) noexcept -> bool {
                if constexpr (requires(const T & s, Level l) { { s.shouldLog(l) } -> std::convertible_to<bool>; }) {
                    return static_cast<const T *>(p)->shouldLog(level);
                } else {
                    return true;
                }
            },
        };
        return k_vtable;
    }
private:
    std::shared_ptr<void> m_storage_sp {};
    const VTable * m_vtable_p = nullptr;
};

static_assert(sink_c<AnySink>);

} // namespace lcf::log
