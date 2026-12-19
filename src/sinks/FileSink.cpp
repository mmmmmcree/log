#include <log/error.h>
#include <log/sinks.h>
#include <log/utils/handle.h>
#include <log/utils/storage.h>

#include "internal/runtime_config.h"
#include "platform/platform.h"

#include <atomic>
#include <cstdio>
#include <memory>
#include <memory_resource>
#include <mutex>
#include <new>
#include <string>
#include <utility>

namespace lcf::log::details {

namespace {

struct FileCloserTraits
{
    static void destroy(std::FILE * file_p) noexcept { (void)std::fclose(file_p); }
};

using UniqueFile = utils::UniqueHandle<std::FILE *, FileCloserTraits>;

const FormatOptions * resolve_format_ptr(const FileSinkOptions & file_options, const FormatOptions * fallback_format_p) noexcept
{
    if (file_options.getFormat().has_value()) { return std::addressof(*file_options.getFormat()); }
    return fallback_format_p;
}

constexpr Level resolve_flush_level(const FileSinkOptions & file_options, std::optional<Level> fallback_flush_level) noexcept
{
    if (file_options.getFlushLevelOverride().has_value()) { return *file_options.getFlushLevelOverride(); }
    return fallback_flush_level.value_or(config::k_default_file_flush_level);
}

} // namespace

struct FileSinkImpl final : SinkBase
{
public:
    FileSinkImpl(std::string_view file_path, UniqueFile file_uh, const FormatOptions * format_options_p, Level flush_level, Level level, std::size_t max_message_bytes, std::size_t max_line_bytes, std::pmr::memory_resource & resource) :
        m_resource(resource),
        m_filter(level),
        m_path(file_path, std::addressof(resource)),
        m_file_uh(std::move(file_uh)),
        m_buffers(format_options_p, true, max_message_bytes, max_line_bytes, resource),
        m_flush_level(std::to_underlying(flush_level)) {}
public:
    void write(const Record & record) override
    {
        if (not m_filter.shouldLog(record.m_level) or not m_file_uh) { return; }
        std::scoped_lock lock {m_mutex};
        const std::string_view line = m_buffers.formatPlain(record);
        if (not line.empty()) {
            (void)std::fwrite(line.data(), 1u, line.size(), m_file_uh.get());
            m_dirty = true;
        }
        const Level flush_level = this->getFlushLevel();
        if (flush_level != Level::eOff and record.m_level >= flush_level) {
            (void)std::fflush(m_file_uh.get());
            m_dirty = false;
        }
    }
    void flush() override
    {
        std::scoped_lock lock {m_mutex};
        if (not m_dirty or not m_file_uh) { return; }
        (void)std::fflush(m_file_uh.get());
        m_dirty = false;
    }
    bool shouldLog(Level level) const noexcept override { return m_filter.shouldLog(level); }
    void destroySelf() noexcept override
    {
        std::pmr::polymorphic_allocator<FileSinkImpl> allocator {std::addressof(m_resource)};
        allocator.delete_object(this);
    }
    void setLevel(Level level) noexcept { m_filter.setLevel(level); }
    Level getLevel() const noexcept { return m_filter.getLevel(); }
    std::string_view getPath() const noexcept { return m_path; }
    void setFormat(const FormatOptions & format_options)
    {
        std::scoped_lock lock {m_mutex};
        m_buffers.setFormat(format_options, m_resource);
    }
    FormatOptions copyFormat() const
    {
        std::scoped_lock lock {m_mutex};
        return m_buffers.toFormatOptions();
    }
    void setFlushLevel(Level level) noexcept { m_flush_level.store(std::to_underlying(level), std::memory_order_relaxed); }
    Level getFlushLevel() const noexcept { return static_cast<Level>(m_flush_level.load(std::memory_order_relaxed)); }
    void setFlushOnWrite(bool flush_on_write) noexcept
    {
        if (flush_on_write) { this->setFlushLevel(Level::eTrace); }
        else if (this->getFlushLevel() == Level::eTrace) { this->setFlushLevel(config::k_default_file_flush_level); }
    }
    bool isFlushingOnWrite() const noexcept { return this->getFlushLevel() == Level::eTrace; }
private:
    mutable std::mutex m_mutex {};
    std::pmr::memory_resource & m_resource;
    SinkLevelFilter m_filter;
    std::pmr::string m_path;
    UniqueFile m_file_uh {};
    SinkFormatBuffers m_buffers;
    std::atomic<std::uint8_t> m_flush_level {std::to_underlying(config::k_default_file_flush_level)};
    bool m_dirty = false;
};

StorageRequirements file_sink_impl_storage_requirements(
    const FileSinkOptions & file_options,
    const FormatOptions * fallback_format_p,
    std::size_t max_message_bytes,
    std::size_t max_line_bytes) noexcept
{
    if (file_options.getPath().empty()) { return {}; }
    return utils::storage_requirements_of<FileSinkImpl>()
        + container_overhead(1u)
        + storage_for_string(file_options.getPath().size())
        + sink_format_buffers_storage_requirements(resolve_format_ptr(file_options, fallback_format_p), max_message_bytes, max_line_bytes);
}

std::expected<utils::SharedHandle<FileSinkImpl *>, std::error_code> make_file_sink_impl(
    const FileSinkOptions & file_options,
    const FormatOptions * fallback_format_p,
    std::optional<Level> fallback_flush_level,
    std::size_t max_message_bytes,
    std::size_t max_line_bytes,
    std::pmr::memory_resource & resource) noexcept
{
    if (file_options.getPath().empty()) { return std::unexpected(make_error_code(errc::empty_file_path)); }
    auto expected_file_p = platform::open_file_utf8(file_options.getPath(), file_options.isTruncating());
    if (not expected_file_p) { return std::unexpected(expected_file_p.error()); }
    UniqueFile file_uh {utils::adopt_handle, *expected_file_p};
    try {
        std::pmr::polymorphic_allocator<FileSinkImpl> allocator {std::addressof(resource)};
        return utils::SharedHandle<FileSinkImpl *>::adopt(allocator.new_object<FileSinkImpl>(
            file_options.getPath(), std::move(file_uh), resolve_format_ptr(file_options, fallback_format_p),
            resolve_flush_level(file_options, fallback_flush_level), file_options.getLevel(), max_message_bytes, max_line_bytes, resource));
    } catch (const std::bad_alloc &) {
        return std::unexpected(make_error_code(errc::out_of_memory));
    } catch (...) {
        return std::unexpected(make_error_code(errc::unexpected_exception));
    }
}

} // namespace lcf::log::details

namespace lcf::log::utils {

void shared_handle_traits<log::details::FileSinkImpl *>::retain(log::details::FileSinkImpl * impl_p) noexcept
{
    if (impl_p) { impl_p->retain(); }
}

void shared_handle_traits<log::details::FileSinkImpl *>::release(log::details::FileSinkImpl * impl_p) noexcept
{
    if (impl_p) { impl_p->release(); }
}

namespace details {

StorageRequirements file_sink_storage_requirements(const FileSinkOptions & file_options) noexcept
{
    return log::details::file_sink_impl_storage_requirements(
        file_options, nullptr, config::k_default_max_message_bytes, config::k_default_max_line_bytes);
}

} // namespace details

} // namespace lcf::log::utils

namespace lcf::log {

AnySink FileSink::toAnySink() const noexcept { return AnySink {m_impl_sh}; }
void FileSink::write(const Record & record) { if (m_impl_sh) { m_impl_sh->write(record); } }
void FileSink::flush() { if (m_impl_sh) { m_impl_sh->flush(); } }
void FileSink::setLevel(Level level) noexcept { if (m_impl_sh) { m_impl_sh->setLevel(level); } }
Level FileSink::getLevel() const noexcept
{
    if (not m_impl_sh) { return Level::eOff; }
    return m_impl_sh->getLevel();
}
bool FileSink::shouldLog(Level level) const noexcept { return m_impl_sh and m_impl_sh->shouldLog(level); }
std::string_view FileSink::getPath() const noexcept
{
    if (not m_impl_sh) { return {}; }
    return m_impl_sh->getPath();
}
void FileSink::setFormat(FormatOptions format_options) { if (m_impl_sh) { m_impl_sh->setFormat(format_options); } }
FormatOptions FileSink::copyFormat() const
{
    if (not m_impl_sh) { return FormatOptions::make_default_file(); }
    return m_impl_sh->copyFormat();
}
void FileSink::setFlushLevel(Level level) noexcept { if (m_impl_sh) { m_impl_sh->setFlushLevel(level); } }
Level FileSink::getFlushLevel() const noexcept
{
    if (not m_impl_sh) { return Level::eOff; }
    return m_impl_sh->getFlushLevel();
}
void FileSink::setFlushOnWrite(bool flush_on_write) noexcept { if (m_impl_sh) { m_impl_sh->setFlushOnWrite(flush_on_write); } }
bool FileSink::isFlushingOnWrite() const noexcept { return m_impl_sh and m_impl_sh->isFlushingOnWrite(); }

std::expected<FileSink, std::error_code> make_file_sink(const FileSinkOptions & options, std::pmr::memory_resource & resource) noexcept
{
    auto expected_impl_sh = details::make_file_sink_impl(
        options, nullptr, std::nullopt, config::k_default_max_message_bytes, config::k_default_max_line_bytes, resource);
    if (not expected_impl_sh) { return std::unexpected(expected_impl_sh.error()); }
    return FileSink {std::move(*expected_impl_sh)};
}

} // namespace lcf::log
