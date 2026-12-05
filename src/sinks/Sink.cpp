#include <log/Sink.h>

#include <memory>
#include <memory_resource>
#include <mutex>
#include <utility>

namespace lcf::log {

Sink::~Sink() = default;

void Sink::setLevel(Level level) noexcept
{
    m_min_level.store(static_cast<std::uint8_t>(level), std::memory_order_relaxed);
}

Level Sink::getLevel() const noexcept
{
    return static_cast<Level>(m_min_level.load(std::memory_order_relaxed));
}

bool Sink::shouldLog(Level level) const noexcept
{
    const Level min_level = this->getLevel();
    return level >= min_level and min_level != Level::eOff;
}

namespace {

class CallbackSinkImpl final : public Sink
{
public:
    explicit CallbackSinkImpl(std::function<void(const Record &)> callback) :
        m_callback(std::move(callback)) {}
public:
    void write(const Record & record) override
    {
        if (not this->shouldLog(record.m_level) or not m_callback) { return; }
        std::scoped_lock lock {m_mutex};
        m_callback(record);
    }
    void flush() override {}
private:
    std::mutex m_mutex;
    std::function<void(const Record &)> m_callback;
};

} // namespace

std::shared_ptr<Sink> make_callback_sink(
    std::function<void(const Record &)> callback,
    std::pmr::memory_resource * resource_p)
{
    auto & resource = resource_p ? *resource_p : *std::pmr::get_default_resource();
    std::pmr::polymorphic_allocator<CallbackSinkImpl> alloc {&resource};
    return std::allocate_shared<CallbackSinkImpl>(alloc, std::move(callback));
}

} // namespace lcf::log
