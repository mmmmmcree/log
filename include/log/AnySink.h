#pragma once

#include <log/config/macros.h>
#include <log/declarations/concepts.h>
#include <log/declarations/enums.h>
#include <log/declarations/structs.h>
#include <log/utils/SharedHandle.h>

#include <atomic>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <memory_resource>
#include <type_traits>
#include <utility>

LCF_LOG_EXPORT
namespace lcf::log {

namespace details {

// Intrusive polymorphic base shared by built-in sinks and custom AnySink adapters; zero wrapper allocation on toAnySink().
struct SinkBase
{
    virtual ~SinkBase() noexcept = default;
    virtual void write(const Record & record) = 0;
    virtual void flush() = 0;
    virtual bool shouldLog(Level) const noexcept { return true; }
    virtual void destroySelf() noexcept = 0;

    void addRef() noexcept { m_ref_count.fetch_add(1u, std::memory_order_relaxed); }
    void release() noexcept
    {
        if (m_ref_count.fetch_sub(1u, std::memory_order_acq_rel) == 1u) {
            this->destroySelf();
        }
    }

    std::atomic<std::uint32_t> m_ref_count {1u};
};

template <sink_c SinkT>
struct SinkModel final : SinkBase
{
    template <typename... Args>
    explicit SinkModel(std::pmr::memory_resource & resource, Args &&... args) :
        m_resource(resource),
        m_sink(std::forward<Args>(args)...) {}

    void write(const Record & record) override { m_sink.write(record); }
    void flush() override { m_sink.flush(); }
    bool shouldLog(Level level) const noexcept override
    {
        if constexpr (requires(const SinkT & s, Level l) { { s.shouldLog(l) } -> std::convertible_to<bool>; }) {
            return m_sink.shouldLog(level);
        } else {
            return true;
        }
    }
    void destroySelf() noexcept override
    {
        std::pmr::polymorphic_allocator<SinkModel> alloc {&m_resource};
        alloc.delete_object(this);
    }

    std::pmr::memory_resource & m_resource;
    SinkT m_sink;
};

template <typename Ptr>
struct PointerSinkAdapter
{
    using SinkT = typename Ptr::element_type;

    void write(const Record & record) { m_ptr->write(record); }
    void flush() { m_ptr->flush(); }
    bool shouldLog(Level level) const noexcept
    {
        if constexpr (requires(const SinkT & s, Level l) { { s.shouldLog(l) } -> std::convertible_to<bool>; }) {
            return m_ptr->shouldLog(level);
        } else {
            return true;
        }
    }

    Ptr m_ptr;
};

template <sink_c SinkT, typename... Args>
SharedHandle<SinkBase> make_sink_model(std::pmr::memory_resource & resource, Args &&... args)
{
    std::pmr::polymorphic_allocator<SinkModel<SinkT>> alloc {&resource};
    return SharedHandle<SinkBase>::adopt(alloc.template new_object<SinkModel<SinkT>>(resource, std::forward<Args>(args)...));
}

} // namespace details

class AnySink
{
public:
    ~AnySink() noexcept = default;
    AnySink() noexcept = default;
    AnySink(std::nullptr_t) noexcept {}
    AnySink(const AnySink &) noexcept = default;
    AnySink(AnySink &&) noexcept = default;
    AnySink & operator=(const AnySink &) noexcept = default;
    AnySink & operator=(AnySink &&) noexcept = default;

    template <typename Handle>
    requires (not std::same_as<std::remove_cvref_t<Handle>, AnySink>)
        and requires(const Handle & h) { { h.toAnySink() } noexcept -> std::same_as<AnySink>; }
    AnySink(const Handle & handle) noexcept : AnySink(handle.toAnySink()) {}

    template <sink_c T>
    requires std::derived_from<T, details::SinkBase>
    AnySink(SharedHandle<T> sink_handle) noexcept :
        m_storage(SharedHandle<details::SinkBase>::adopt(sink_handle.detach())) {}

    template <sink_c T, typename Traits>
    requires (not (std::derived_from<T, details::SinkBase> and std::same_as<Traits, SharedHandleTraits<T>>))
    AnySink(SharedHandle<T, Traits> sink_handle, std::pmr::memory_resource & resource = *std::pmr::get_default_resource())
    {
        if (not sink_handle) { return; }
        m_storage = details::make_sink_model<details::PointerSinkAdapter<SharedHandle<T, Traits>>>(resource, std::move(sink_handle));
    }

    template <sink_c T>
    AnySink(std::shared_ptr<T> sink_sp, std::pmr::memory_resource & resource = *std::pmr::get_default_resource())
    {
        if (not sink_sp) { return; }
        m_storage = details::make_sink_model<details::PointerSinkAdapter<std::shared_ptr<T>>>(resource, std::move(sink_sp));
    }

    template <typename T>
    requires sink_c<std::remove_cvref_t<T>>
        and (not std::same_as<std::remove_cvref_t<T>, AnySink>)
        and (not requires(const std::remove_cvref_t<T> & h) { { h.toAnySink() } noexcept -> std::same_as<AnySink>; })
    AnySink(T && sink, std::pmr::memory_resource & resource = *std::pmr::get_default_resource()) :
        m_storage(details::make_sink_model<std::remove_cvref_t<T>>(resource, std::forward<T>(sink))) {}
public:
    explicit operator bool() const noexcept { return static_cast<bool>(m_storage); }
    bool operator==(const AnySink &) const noexcept = default;
    void write(const Record & record) const { if (m_storage) { m_storage->write(record); } }
    void flush() const { if (m_storage) { m_storage->flush(); } }
    bool shouldLog(Level level) const noexcept { return m_storage and m_storage->shouldLog(level); }
private:
    SharedHandle<details::SinkBase> m_storage {};
};

static_assert(sink_c<AnySink>);
static_assert(sizeof(AnySink) == sizeof(void *));

} // namespace lcf::log
