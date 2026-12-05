#include <log/sinks.h>

#include "internal/runtime_config.h"

#include <memory>
#include <memory_resource>
#include <mutex>
#include <utility>

namespace lcf::log {

struct CallbackSink::Impl
{
    std::mutex m_mutex;
    details::SinkLevelFilter m_filter;
    std::function<void(const Record &)> m_callback;

    explicit Impl(std::function<void(const Record &)> callback) : m_callback(std::move(callback)) {}

    void write(const Record & record)
    {
        if (not m_filter.shouldLog(record.m_level) or not m_callback) { return; }
        std::scoped_lock lock {m_mutex};
        m_callback(record);
    }

    void flush() noexcept {}
    void setLevel(Level level) noexcept { m_filter.setLevel(level); }
    Level getLevel() const noexcept { return m_filter.getLevel(); }
    bool shouldLog(Level level) const noexcept { return m_filter.shouldLog(level); }
};

CallbackSink CallbackSink::create(std::function<void(const Record &)> callback, std::pmr::memory_resource * resource_p)
{
    auto & resource = resource_p ? *resource_p : *std::pmr::get_default_resource();
    std::pmr::polymorphic_allocator<Impl> alloc {&resource};
    return CallbackSink {std::allocate_shared<Impl>(alloc, std::move(callback))};
}

CallbackSink::~CallbackSink() noexcept = default;
AnySink CallbackSink::toAnySink() const noexcept { return AnySink::from_shared(m_impl_sp); }
void CallbackSink::write(const Record & record) { if (m_impl_sp) { m_impl_sp->write(record); } }
void CallbackSink::flush() { if (m_impl_sp) { m_impl_sp->flush(); } }
void CallbackSink::setLevel(Level level) noexcept { if (m_impl_sp) { m_impl_sp->setLevel(level); } }
Level CallbackSink::getLevel() const noexcept { return m_impl_sp ? m_impl_sp->getLevel() : Level::eOff; }
bool CallbackSink::shouldLog(Level level) const noexcept { return m_impl_sp and m_impl_sp->shouldLog(level); }

CallbackSink make_callback_sink(std::function<void(const Record &)> callback, std::pmr::memory_resource * resource_p)
{
    return CallbackSink::create(std::move(callback), resource_p);
}

} // namespace lcf::log
