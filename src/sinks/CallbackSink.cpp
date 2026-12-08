#include <log/sinks.h>

#include "internal/runtime_config.h"

#include <memory>
#include <memory_resource>
#include <mutex>
#include <utility>

namespace lcf::log {

struct CallbackSink::Impl
{
public:
    explicit Impl(std::function<void(const Record &)> callback) : m_callback(std::move(callback)) {}
public:
    void write(const Record & record)
    {
        if (not m_filter.shouldLog(record.m_level) or not m_callback) { return; }
        std::scoped_lock lock {m_mutex};
        m_callback(record);
    }
    void flush() noexcept {}
    void setLevel(Level level) noexcept { m_filter.setLevel(level); }
    [[nodiscard]] Level getLevel() const noexcept { return m_filter.getLevel(); }
    [[nodiscard]] bool shouldLog(Level level) const noexcept { return m_filter.shouldLog(level); }
private:
    std::mutex m_mutex {};
    details::SinkLevelFilter m_filter {};
    std::function<void(const Record &)> m_callback {};
};

CallbackSink::~CallbackSink() noexcept = default;
AnySink CallbackSink::toAnySink() const noexcept { return AnySink {m_impl_sp}; }
void CallbackSink::write(const Record & record) { if (m_impl_sp) { m_impl_sp->write(record); } }
void CallbackSink::flush() { if (m_impl_sp) { m_impl_sp->flush(); } }
void CallbackSink::setLevel(Level level) noexcept { if (m_impl_sp) { m_impl_sp->setLevel(level); } }
Level CallbackSink::getLevel() const noexcept { return m_impl_sp ? m_impl_sp->getLevel() : Level::eOff; }
bool CallbackSink::shouldLog(Level level) const noexcept { return m_impl_sp and m_impl_sp->shouldLog(level); }

namespace details {

CallbackSink SinkAccess::make_callback_pmr(std::function<void(const Record &)> callback, std::pmr::memory_resource & resource)
{
    std::pmr::polymorphic_allocator<CallbackSink::Impl> alloc {&resource};
    return CallbackSink {std::allocate_shared<CallbackSink::Impl>(alloc, std::move(callback))};
}

} // namespace details

CallbackSink make_callback_sink(std::function<void(const Record &)> callback, std::pmr::memory_resource & resource)
{
    return details::SinkAccess::make_callback_pmr(std::move(callback), resource);
}

} // namespace lcf::log
