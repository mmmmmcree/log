#include <log/sinks.h>
#include <log/core/error.h>

#include "internal/runtime_config.h"

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <filesystem>
#include <fstream>
#include <memory>
#include <memory_resource>
#include <mutex>
#include <string>
#include <utility>

namespace lcf::log {

namespace {

namespace stdr = std::ranges;

std::filesystem::path utf8_to_fs_path(std::string_view utf8);

} // namespace

struct FileSink::Impl
{
    Impl(std::string_view path, std::ofstream stream, const FormatOptions & format, Level flush_level, Level level, std::size_t max_message_bytes, std::size_t max_line_bytes, std::pmr::memory_resource & resource) :
        m_resource_p(&resource),
        m_filter(level),
        m_path(path.data(), path.size(), &resource),
        m_stream(std::move(stream)),
        m_buffers(format, max_message_bytes, max_line_bytes, resource),
        m_flush_level(static_cast<std::uint8_t>(flush_level)) {}

    void write(const Record & record)
    {
        if (not m_filter.shouldLog(record.m_level)) { return; }
        std::scoped_lock lock {m_mutex};
        const std::string_view line = m_buffers.formatPlain(record);
        m_stream.write(line.data(), static_cast<std::streamsize>(line.size()));
        m_dirty = true;
        const Level flush_level = this->getFlushLevel();
        if (flush_level != Level::eOff and record.m_level >= flush_level) {
            m_stream.flush();
            m_dirty = false;
        }
    }
    void flush()
    {
        std::scoped_lock lock {m_mutex};
        if (not m_dirty) { return; }
        m_stream.flush();
        m_dirty = false;
    }
    void setLevel(Level level) noexcept { m_filter.setLevel(level); }
    Level getLevel() const noexcept { return m_filter.getLevel(); }
    bool shouldLog(Level level) const noexcept { return m_filter.shouldLog(level); }
    std::string_view getPath() const noexcept { return {m_path.data(), m_path.size()}; }
    void setFormat(const FormatOptions & format)
    {
        std::scoped_lock lock {m_mutex};
        m_buffers.setFormat(format, *m_resource_p);
    }
    FormatOptions getFormat() const
    {
        std::scoped_lock lock {m_mutex};
        return m_buffers.toFormatOptions();
    }
    void setFlushLevel(Level level) noexcept { m_flush_level.store(static_cast<std::uint8_t>(level), std::memory_order_relaxed); }
    Level getFlushLevel() const noexcept { return static_cast<Level>(m_flush_level.load(std::memory_order_relaxed)); }
    void setFlushOnWrite(bool flush_on_write) noexcept { this->setFlushLevel(flush_on_write ? Level::eTrace : Level::eOff); }
    bool flushesOnWrite() const noexcept { return this->getFlushLevel() == Level::eTrace; }

    mutable std::mutex m_mutex;
    std::pmr::memory_resource * m_resource_p = nullptr;
    details::SinkLevelFilter m_filter;
    std::pmr::string m_path;
    std::ofstream m_stream;
    details::SinkFormatBuffers m_buffers;
    std::atomic<std::uint8_t> m_flush_level {static_cast<std::uint8_t>(config::k_default_file_flush_level)};
    bool m_dirty = false;
};

std::expected<FileSink, std::error_code> FileSink::create(FileSinkOptions options, std::pmr::memory_resource * resource_p)
{
    auto & resource = resource_p ? *resource_p : *std::pmr::get_default_resource();
    return details::SinkAccess::try_make_file_pmr(std::move(options), config::k_default_max_message_bytes, config::k_default_max_line_bytes, resource);
}

FileSink::~FileSink() noexcept = default;
AnySink FileSink::toAnySink() const noexcept { return AnySink::from_shared(m_impl_sp); }
void FileSink::write(const Record & record) { if (m_impl_sp) { m_impl_sp->write(record); } }
void FileSink::flush() { if (m_impl_sp) { m_impl_sp->flush(); } }
void FileSink::setLevel(Level level) noexcept { if (m_impl_sp) { m_impl_sp->setLevel(level); } }
Level FileSink::getLevel() const noexcept { return m_impl_sp ? m_impl_sp->getLevel() : Level::eOff; }
bool FileSink::shouldLog(Level level) const noexcept { return m_impl_sp and m_impl_sp->shouldLog(level); }
std::string_view FileSink::getPath() const noexcept { return m_impl_sp ? m_impl_sp->getPath() : std::string_view {}; }
void FileSink::setFormat(FormatOptions format) { if (m_impl_sp) { m_impl_sp->setFormat(format); } }
FormatOptions FileSink::getFormat() const { return m_impl_sp ? m_impl_sp->getFormat() : FormatOptions::make_default_file(); }
void FileSink::setFlushLevel(Level level) noexcept { if (m_impl_sp) { m_impl_sp->setFlushLevel(level); } }
Level FileSink::getFlushLevel() const noexcept { return m_impl_sp ? m_impl_sp->getFlushLevel() : Level::eOff; }
void FileSink::setFlushOnWrite(bool flush_on_write) noexcept { if (m_impl_sp) { m_impl_sp->setFlushOnWrite(flush_on_write); } }
bool FileSink::flushesOnWrite() const noexcept { return m_impl_sp and m_impl_sp->flushesOnWrite(); }

namespace details {

StorageRequirements SinkAccess::file_storage_requirements(const FileSinkOptions & options, std::size_t max_message_bytes, std::size_t max_line_bytes) noexcept
{
    StorageRequirements req {};
    req += storage_for_shared<FileSink::Impl>();
    req += storage_for_string(options.getPath().size());
    req += SinkFormatBuffers::storage_requirements(options.getFormat(), max_message_bytes, max_line_bytes);
    return req;
}

std::expected<FileSink, std::error_code> SinkAccess::try_make_file_pmr(FileSinkOptions options, std::size_t max_message_bytes, std::size_t max_line_bytes, std::pmr::memory_resource & resource)
{
    if (options.getPath().empty()) { return std::unexpected(make_error_code(errc::empty_file_path)); }
    const std::filesystem::path fs_path = utf8_to_fs_path(options.getPath());
    if (const std::filesystem::path parent = fs_path.parent_path(); not parent.empty()) {
        std::error_code ec;
        std::filesystem::create_directories(parent, ec);
        if (ec) { return std::unexpected(ec); }
    }
    const std::ios::openmode mode = std::ios::binary | (options.isTruncate() ? std::ios::trunc : std::ios::app);
    std::ofstream stream {fs_path, mode};
    if (not stream.is_open()) {
        return std::unexpected(errno != 0 ? std::error_code {errno, std::generic_category()} : make_error_code(errc::file_open_failed));
    }
    try {
        std::pmr::polymorphic_allocator<FileSink::Impl> alloc {&resource};
        return FileSink {std::allocate_shared<FileSink::Impl>(alloc, std::string_view {options.getPath()}, std::move(stream), options.getFormat(), options.getFlushLevel(), options.getLevel(), max_message_bytes, max_line_bytes, resource)};
    } catch (const std::bad_alloc &) {
        return std::unexpected(make_error_code(errc::out_of_memory));
    }
}

} // namespace details

std::expected<FileSink, std::error_code> try_make_file_sink(FileSinkOptions options, std::pmr::memory_resource * resource_p)
{
    return FileSink::create(std::move(options), resource_p);
}

namespace {

std::filesystem::path utf8_to_fs_path(std::string_view utf8)
{
    std::u8string u8(utf8.size(), u8'\0');
    stdr::transform(utf8, u8.begin(), [](char ch) noexcept { return static_cast<char8_t>(static_cast<unsigned char>(ch)); });
    return std::filesystem::path {std::move(u8)};
}

} // namespace

} // namespace lcf::log
