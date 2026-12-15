#include <log/error.h>
#include <log/sinks.h>
#include <log/utils/UniqueHandle.h>
#include <log/utils/storage.h>

#include "internal/runtime_config.h"

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <memory_resource>
#include <mutex>
#include <string>
#include <utility>

#if defined(_WIN32)
    #include <share.h>
#endif

namespace lcf::log {

namespace {

namespace stdr = std::ranges;

struct FileCloserTraits : DefaultUniqueHandleTraits<std::FILE *>
{
    static void close(std::FILE * file_p) noexcept { (void)std::fclose(file_p); }
};

using UniqueFile = UniqueHandle<std::FILE *, FileCloserTraits>;

std::filesystem::path utf8_to_fs_path(std::string_view utf8_path);
std::expected<UniqueFile, std::error_code> open_file(const std::filesystem::path & fs_path, bool truncate) noexcept;
FormatOptions resolve_format(const FileSinkOptions & file_options);

} // namespace

namespace details {

struct FileSinkImpl final : SinkBase
{
public:
    FileSinkImpl(std::string_view file_path, UniqueFile file, const FormatOptions & format_options, Level flush_level, Level level, std::size_t max_message_bytes, std::size_t max_line_bytes, std::pmr::memory_resource & resource) :
        m_resource(resource),
        m_filter(level),
        m_path(file_path, std::addressof(resource)),
        m_file(std::move(file)),
        m_buffers(format_options, max_message_bytes, max_line_bytes, resource),
        m_flush_level(std::to_underlying(flush_level)) {}
public:
    void write(const Record & record) override
    {
        if (not m_filter.shouldLog(record.m_level) or not m_file) { return; }
        std::scoped_lock lock {m_mutex};
        const std::string_view line = m_buffers.formatPlain(record);
        if (not line.empty()) {
            (void)std::fwrite(line.data(), 1u, line.size(), m_file.get());
            m_dirty = true;
        }
        const Level flush_level = this->getFlushLevel();
        if (flush_level != Level::eOff and record.m_level >= flush_level) {
            (void)std::fflush(m_file.get());
            m_dirty = false;
        }
    }
    void flush() override
    {
        std::scoped_lock lock {m_mutex};
        if (not m_dirty or not m_file) { return; }
        (void)std::fflush(m_file.get());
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
    FormatOptions getFormat() const
    {
        std::scoped_lock lock {m_mutex};
        return m_buffers.toFormatOptions();
    }
    void setFlushLevel(Level level) noexcept { m_flush_level.store(std::to_underlying(level), std::memory_order_relaxed); }
    Level getFlushLevel() const noexcept { return static_cast<Level>(m_flush_level.load(std::memory_order_relaxed)); }
    void setFlushOnWrite(bool flush_on_write) noexcept
    {
        if (flush_on_write) { this->setFlushLevel(Level::eTrace); }
        else { this->setFlushLevel(Level::eOff); }
    }
    bool isFlushingOnWrite() const noexcept { return this->getFlushLevel() == Level::eTrace; }
private:
    mutable std::mutex m_mutex {};
    std::pmr::memory_resource & m_resource;
    SinkLevelFilter m_filter;
    std::pmr::string m_path;
    UniqueFile m_file {};
    SinkFormatBuffers m_buffers;
    std::atomic<std::uint8_t> m_flush_level {std::to_underlying(config::k_default_file_flush_level)};
    bool m_dirty = false;
};

template <>
StorageRequirements storage_requirements_of<FileSinkImpl>(const FileSinkOptions & file_options, std::size_t max_message_bytes, std::size_t max_line_bytes) noexcept
{
    return storage_requirements_of<FileSinkImpl>()
        + container_overhead(1u)
        + storage_for_string(file_options.getPath().size())
        + storage_requirements_of<SinkFormatBuffers>(resolve_format(file_options), max_message_bytes, max_line_bytes);
}

std::expected<FileSink, std::error_code> SinkAccess::makeFilePmr(const FileSinkOptions & file_options, std::size_t max_message_bytes, std::size_t max_line_bytes, std::pmr::memory_resource & resource) noexcept
{
    if (file_options.getPath().empty()) { return std::unexpected(make_error_code(errc::empty_file_path)); }
    try {
        const std::filesystem::path fs_path = utf8_to_fs_path(file_options.getPath());
        if (const std::filesystem::path parent_path = fs_path.parent_path(); not parent_path.empty()) {
            std::error_code ec;
            std::filesystem::create_directories(parent_path, ec);
            if (ec) { return std::unexpected(ec); }
        }
        auto expected_file = open_file(fs_path, file_options.isTruncating());
        if (not expected_file) { return std::unexpected(expected_file.error()); }
        std::pmr::polymorphic_allocator<FileSinkImpl> allocator {std::addressof(resource)};
        return FileSink {SharedHandle<FileSinkImpl>::adopt(allocator.new_object<FileSinkImpl>(
            file_options.getPath(), std::move(*expected_file), resolve_format(file_options),
            file_options.getFlushLevel(), file_options.getLevel(), max_message_bytes, max_line_bytes, resource))};
    } catch (const std::bad_alloc &) {
        return std::unexpected(make_error_code(errc::out_of_memory));
    } catch (...) {
        return std::unexpected(make_error_code(errc::unexpected_exception));
    }
}

} // namespace details

void SharedHandleTraits<details::FileSinkImpl>::addRef(details::FileSinkImpl * impl_p) noexcept
{
    if (impl_p) { impl_p->addRef(); }
}

void SharedHandleTraits<details::FileSinkImpl>::release(details::FileSinkImpl * impl_p) noexcept
{
    if (impl_p) { impl_p->release(); }
}

AnySink FileSink::toAnySink() const noexcept { return AnySink {SharedHandle<details::SinkBase>::retain(m_impl_sh.get())}; }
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
FormatOptions FileSink::getFormat() const
{
    if (not m_impl_sh) { return FormatOptions::make_default_file(); }
    return m_impl_sh->getFormat();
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
    return details::SinkAccess::makeFilePmr(options, config::k_default_max_message_bytes, config::k_default_max_line_bytes, resource);
}

template <>
StorageRequirements storage_requirements_of<FileSink>(const FileSinkOptions & file_options) noexcept
{
    if (file_options.getPath().empty()) { return {}; }
    return details::storage_requirements_of<details::FileSinkImpl>(
        file_options, config::k_default_max_message_bytes, config::k_default_max_line_bytes);
}

namespace {

std::filesystem::path utf8_to_fs_path(std::string_view utf8_path)
{
    std::u8string u8_path(utf8_path.size(), u8'\0');
    stdr::transform(utf8_path, u8_path.begin(), [](char ch) noexcept { return static_cast<char8_t>(static_cast<unsigned char>(ch)); });
    return std::filesystem::path {std::move(u8_path)};
}

std::expected<UniqueFile, std::error_code> open_file(const std::filesystem::path & fs_path, bool truncate) noexcept
{
    errno = 0;
#if defined(_WIN32)
    // _wfsopen with _SH_DENYNO allows concurrent readers while the log file remains open.
    const wchar_t * open_mode_p = L"ab";
    if (truncate) { open_mode_p = L"wb"; }
    std::FILE * file_p = ::_wfsopen(fs_path.c_str(), open_mode_p, _SH_DENYNO);
#else
    const char * open_mode_p = "ab";
    if (truncate) { open_mode_p = "wb"; }
    std::FILE * file_p = std::fopen(fs_path.c_str(), open_mode_p);
#endif
    if (file_p == nullptr) {
        if (const int open_errno = errno; open_errno != 0) {
            return std::unexpected(std::error_code {open_errno, std::generic_category()});
        }
        return std::unexpected(make_error_code(errc::file_open_failed));
    }
    return UniqueFile {file_p};
}

FormatOptions resolve_format(const FileSinkOptions & file_options)
{
    if (file_options.hasCustomFormat()) { return *file_options.getFormat(); }
    return FormatOptions::make_default_file();
}

} // namespace

} // namespace lcf::log
