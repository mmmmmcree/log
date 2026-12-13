#include <log/sinks.h>

#include "internal/runtime_config.h"

#include <memory_resource>
#include <mutex>
#include <utility>

namespace lcf::log {

namespace details {

struct CallbackSinkImpl final : SinkBase
{
public:
    CallbackSinkImpl(std::function<void(const Record &)> callback, std::pmr::memory_resource & resource) :
        m_resource(resource),
        m_callback(std::move(callback)) {}
public:
    void write(const Record & record) override
    {
        if (not m_filter.shouldLog(record.m_level) or not m_callback) { return; }
        std::scoped_lock lock {m_mutex};
        m_callback(record);
    }
    void flush() noexcept override {}
    bool shouldLog(Level level) const noexcept override { return m_filter.shouldLog(level); }
    void destroySelf() noexcept override
    {
        std::pmr::polymorphic_allocator<CallbackSinkImpl> alloc {&m_resource};
        alloc.delete_object(this);
    }
    void setLevel(Level level) noexcept { m_filter.setLevel(level); }
    Level getLevel() const noexcept { return m_filter.getLevel(); }
private:
    std::mutex m_mutex {};
    std::pmr::memory_resource & m_resource;
    SinkLevelFilter m_filter {};
    std::function<void(const Record &)> m_callback {};
};

CallbackSink SinkAccess::make_callback_pmr(std::function<void(const Record &)> callback, std::pmr::memory_resource & resource)
{
    std::pmr::polymorphic_allocator<CallbackSinkImpl> alloc {&resource};
    return CallbackSink {SharedHandle<CallbackSinkImpl>::adopt(
        alloc.new_object<CallbackSinkImpl>(std::move(callback), resource))};
}

} // namespace details

void SharedHandleTraits<details::CallbackSinkImpl>::addRef(details::CallbackSinkImpl * ptr) noexcept
{
    if (ptr) { ptr->addRef(); }
}

void SharedHandleTraits<details::CallbackSinkImpl>::release(details::CallbackSinkImpl * ptr) noexcept
{
    if (ptr) { ptr->release(); }
}

AnySink CallbackSink::toAnySink() const noexcept { return AnySink {SharedHandle<details::SinkBase>::retain(m_impl.get())}; }
void CallbackSink::write(const Record & record) { if (m_impl) { m_impl->write(record); } }
void CallbackSink::flush() { if (m_impl) { m_impl->flush(); } }
void CallbackSink::setLevel(Level level) noexcept { if (m_impl) { m_impl->setLevel(level); } }
Level CallbackSink::getLevel() const noexcept { return m_impl ? m_impl->getLevel() : Level::eOff; }
bool CallbackSink::shouldLog(Level level) const noexcept { return m_impl and m_impl->shouldLog(level); }

CallbackSink make_callback_sink(std::function<void(const Record &)> callback, std::pmr::memory_resource & resource)
{
    return details::SinkAccess::make_callback_pmr(std::move(callback), resource);
}

} // namespace lcf::log
