#include <log/sinks.h>

#include "internal/runtime_config.h"

#include <memory>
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
        std::pmr::polymorphic_allocator<CallbackSinkImpl> allocator {std::addressof(m_resource)};
        allocator.delete_object(this);
    }
    void setLevel(Level level) noexcept { m_filter.setLevel(level); }
    Level getLevel() const noexcept { return m_filter.getLevel(); }
private:
    std::mutex m_mutex {};
    std::pmr::memory_resource & m_resource;
    SinkLevelFilter m_filter {};
    std::function<void(const Record &)> m_callback {};
};

CallbackSink SinkAccess::makeCallbackPmr(std::function<void(const Record &)> callback, std::pmr::memory_resource & resource)
{
    std::pmr::polymorphic_allocator<CallbackSinkImpl> allocator {std::addressof(resource)};
    return CallbackSink {SharedHandle<CallbackSinkImpl>::adopt(
        allocator.new_object<CallbackSinkImpl>(std::move(callback), resource))};
}

} // namespace details

void SharedHandleTraits<details::CallbackSinkImpl>::addRef(details::CallbackSinkImpl * impl_p) noexcept
{
    if (impl_p) { impl_p->addRef(); }
}

void SharedHandleTraits<details::CallbackSinkImpl>::release(details::CallbackSinkImpl * impl_p) noexcept
{
    if (impl_p) { impl_p->release(); }
}

AnySink CallbackSink::toAnySink() const noexcept { return AnySink {SharedHandle<details::SinkBase>::retain(m_impl_sh.get())}; }
void CallbackSink::write(const Record & record) { if (m_impl_sh) { m_impl_sh->write(record); } }
void CallbackSink::flush() { if (m_impl_sh) { m_impl_sh->flush(); } }
void CallbackSink::setLevel(Level level) noexcept { if (m_impl_sh) { m_impl_sh->setLevel(level); } }
Level CallbackSink::getLevel() const noexcept
{
    if (not m_impl_sh) { return Level::eOff; }
    return m_impl_sh->getLevel();
}
bool CallbackSink::shouldLog(Level level) const noexcept { return m_impl_sh and m_impl_sh->shouldLog(level); }

CallbackSink make_callback_sink(std::function<void(const Record &)> callback, std::pmr::memory_resource & resource)
{
    return details::SinkAccess::makeCallbackPmr(std::move(callback), resource);
}

} // namespace lcf::log
