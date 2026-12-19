#include <log/error.h>
#include <log/sinks.h>

#include "internal/runtime_config.h"

#include <memory>
#include <memory_resource>
#include <mutex>
#include <new>
#include <utility>

namespace lcf::log::details {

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

} // namespace lcf::log::details

namespace lcf::log::utils {

void shared_handle_traits<log::details::CallbackSinkImpl *>::retain(log::details::CallbackSinkImpl * impl_p) noexcept
{
    if (impl_p) { impl_p->retain(); }
}

void shared_handle_traits<log::details::CallbackSinkImpl *>::release(log::details::CallbackSinkImpl * impl_p) noexcept
{
    if (impl_p) { impl_p->release(); }
}

} // namespace lcf::log::utils

namespace lcf::log {

AnySink CallbackSink::toAnySink() const noexcept { return AnySink {m_impl_sh}; }
void CallbackSink::write(const Record & record) { if (m_impl_sh) { m_impl_sh->write(record); } }
void CallbackSink::flush() { if (m_impl_sh) { m_impl_sh->flush(); } }
void CallbackSink::setLevel(Level level) noexcept { if (m_impl_sh) { m_impl_sh->setLevel(level); } }
Level CallbackSink::getLevel() const noexcept
{
    if (not m_impl_sh) { return Level::eOff; }
    return m_impl_sh->getLevel();
}
bool CallbackSink::shouldLog(Level level) const noexcept { return m_impl_sh and m_impl_sh->shouldLog(level); }

std::expected<CallbackSink, std::error_code> make_callback_sink(std::function<void(const Record &)> callback, std::pmr::memory_resource & resource) noexcept
{
    try {
        std::pmr::polymorphic_allocator<details::CallbackSinkImpl> allocator {std::addressof(resource)};
        return CallbackSink {utils::SharedHandle<details::CallbackSinkImpl *>::adopt(
            allocator.new_object<details::CallbackSinkImpl>(std::move(callback), resource))};
    } catch (const std::bad_alloc &) {
        return std::unexpected(make_error_code(errc::out_of_memory));
    } catch (...) {
        return std::unexpected(make_error_code(errc::unexpected_exception));
    }
}

} // namespace lcf::log
