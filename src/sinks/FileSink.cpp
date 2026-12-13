#include <log/error.h>
#include <log/sinks.h>
#include <log/utils/UniqueHandle.h>

#include "internal/runtime_config.h"

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cstdio>
#include <filesystem>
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

std::filesystem::path utf8_to_fs_path(std::string_view utf8);
std::expected<UniqueFile, std::error_code> open_file(const std::filesystem::path & fs_path, bool truncate) noexcept;
FormatOptions resolve_format(const FileSinkOptions & options);

} // namespace

namespace details {

struct FileSinkImpl final : SinkBase
{
public:
    FileSinkImpl(std::string_view path, UniqueFile file, const FormatOptions & format, Level flush_level, Level level, std::size_t max_message_bytes, std::size_t max_line_bytes, std::pmr::memory_resource & resource) :
        m_resource(resource),
        m_filter(level),
        m_path(path.data(), path.size(), &resource),
        m_file(std::move(file)),
        m_buffers(format, max_message_bytes, max_line_bytes, resource),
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
        std::pmr::polymorphic_allocator<FileSinkImpl> alloc {&m_resource};
        alloc.delete_object(this);
    }
    void setLevel(Level level) noexcept { m_filter.setLevel(level); }
    Level getLevel() const noexcept { return m_filter.getLevel(); }
    std::string_view getPath() const noexcept { return {m_path.data(), m_path.size()}; }
    void setFormat(const FormatOptions & format)
    {
        std::scoped_lock lock {m_mutex};
        m_buffers.setFormat(format, m_resource);
    }
    FormatOptions getFormat() const
    {
        std::scoped_lock lock {m_mutex};
        return m_buffers.toFormatOptions();
    }
    void setFlushLevel(Level level) noexcept { m_flush_level.store(std::to_underlying(level), std::memory_order_relaxed); }
    Level getFlushLevel() const noexcept { return static_cast<Level>(m_flush_level.load(std::memory_order_relaxed)); }
    void setFlushOnWrite(bool flush_on_write) noexcept { this->setFlushLevel(flush_on_write ? Level::eTrace : Level::eOff); }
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

StorageRequirements SinkAccess::file_storage_requirements(const FileSinkOptions & options, std::size_t max_message_bytes, std::size_t max_line_bytes) noexcept
{
    StorageRequirements req {};
    req += StorageRequirements::for_type<FileSinkImpl>();
    req += container_overhead(1u);
    req += storage_for_string(options.getPath().size());
    req += SinkFormatBuffers::storage_requirements(resolve_format(options), max_message_bytes, max_line_bytes);
    return req;
}

std::expected<FileSink, std::error_code> SinkAccess::make_file_pmr(const FileSinkOptions & options, std::size_t max_message_bytes, std::size_t max_line_bytes, std::pmr::memory_resource & resource) noexcept
{
    if (options.getPath().empty()) { return std::unexpected(make_error_code(errc::empty_file_path)); }
    try {
        const std::filesystem::path fs_path = utf8_to_fs_path(options.getPath());
        if (const std::filesystem::path parent = fs_path.parent_path(); not parent.empty()) {
            std::error_code ec;
            std::filesystem::create_directories(parent, ec);
            if (ec) { return std::unexpected(ec); }
        }
        auto file = open_file(fs_path, options.isTruncating());
        if (not file) { return std::unexpected(file.error()); }
        std::pmr::polymorphic_allocator<FileSinkImpl> alloc {&resource};
        return FileSink {SharedHandle<FileSinkImpl>::adopt(alloc.new_object<FileSinkImpl>(
            options.getPath(), std::move(*file), resolve_format(options),
            options.getFlushLevel(), options.getLevel(), max_message_bytes, max_line_bytes, resource))};
    } catch (const std::bad_alloc &) {
        return std::unexpected(make_error_code(errc::out_of_memory));
    } catch (...) {
        return std::unexpected(make_error_code(errc::unexpected_exception));
    }
}

} // namespace details

void SharedHandleTraits<details::FileSinkImpl>::addRef(details::FileSinkImpl * ptr) noexcept
{
    if (ptr) { ptr->addRef(); }
}

void SharedHandleTraits<details::FileSinkImpl>::release(details::FileSinkImpl * ptr) noexcept
{
    if (ptr) { ptr->release(); }
}

AnySink FileSink::toAnySink() const noexcept { return AnySink {SharedHandle<details::SinkBase>::retain(m_impl.get())}; }
void FileSink::write(const Record & record) { if (m_impl) { m_impl->write(record); } }
void FileSink::flush() { if (m_impl) { m_impl->flush(); } }
void FileSink::setLevel(Level level) noexcept { if (m_impl) { m_impl->setLevel(level); } }
Level FileSink::getLevel() const noexcept { return m_impl ? m_impl->getLevel() : Level::eOff; }
bool FileSink::shouldLog(Level level) const noexcept { return m_impl and m_impl->shouldLog(level); }
std::string_view FileSink::getPath() const noexcept { return m_impl ? m_impl->getPath() : std::string_view {}; }
void FileSink::setFormat(FormatOptions format) { if (m_impl) { m_impl->setFormat(format); } }
FormatOptions FileSink::getFormat() const { return m_impl ? m_impl->getFormat() : FormatOptions::make_default_file(); }
void FileSink::setFlushLevel(Level level) noexcept { if (m_impl) { m_impl->setFlushLevel(level); } }
Level FileSink::getFlushLevel() const noexcept { return m_impl ? m_impl->getFlushLevel() : Level::eOff; }
void FileSink::setFlushOnWrite(bool flush_on_write) noexcept { if (m_impl) { m_impl->setFlushOnWrite(flush_on_write); } }
bool FileSink::isFlushingOnWrite() const noexcept { return m_impl and m_impl->isFlushingOnWrite(); }

std::expected<FileSink, std::error_code> make_file_sink(const FileSinkOptions & options, std::pmr::memory_resource & resource) noexcept
{
    return details::SinkAccess::make_file_pmr(options, config::k_default_max_message_bytes, config::k_default_max_line_bytes, resource);
}

namespace {

std::filesystem::path utf8_to_fs_path(std::string_view utf8)
{
    std::u8string u8(utf8.size(), u8'\0');
    stdr::transform(utf8, u8.begin(), [](char ch) noexcept { return static_cast<char8_t>(static_cast<unsigned char>(ch)); });
    return std::filesystem::path {std::move(u8)};
}

std::expected<UniqueFile, std::error_code> open_file(const std::filesystem::path & fs_path, bool truncate) noexcept
{
    errno = 0;
#if defined(_WIN32)
    // _wfsopen with _SH_DENYNO allows concurrent readers while the log file remains open.
    const wchar_t * mode = truncate ? L"wb" : L"ab";
    std::FILE * file_p = ::_wfsopen(fs_path.c_str(), mode, _SH_DENYNO);
#else
    const char * mode = truncate ? "wb" : "ab";
    std::FILE * file_p = std::fopen(fs_path.c_str(), mode);
#endif
    if (file_p == nullptr) {
        const int open_err = errno;
        return std::unexpected(open_err != 0 ? std::error_code {open_err, std::generic_category()} : make_error_code(errc::file_open_failed));
    }
    return UniqueFile {file_p};
}

FormatOptions resolve_format(const FileSinkOptions & options)
{
    return options.hasCustomFormat() ? *options.getFormat() : FormatOptions::make_default_file();
}

} // namespace

} // namespace lcf::log
