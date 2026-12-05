#include <log/core/error.h>
#include <log/sink.h>

#include "internal/runtime_config.h"

#include <algorithm>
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

constexpr std::size_t k_default_file_message_bytes = 512;
constexpr std::size_t k_default_file_line_bytes = 2048;
constexpr std::size_t k_file_section_extra_bytes = 256;

std::filesystem::path utf8_to_fs_path(std::string_view utf8)
{
    std::u8string u8;
    u8.reserve(utf8.size());
    for (char ch : utf8) {
        u8.push_back(static_cast<char8_t>(static_cast<unsigned char>(ch)));
    }
    return std::filesystem::path {std::move(u8)};
}

class FileSinkImpl final : public Sink
{
public:
    FileSinkImpl(
        std::ofstream stream,
        const FormatOptions & format,
        bool flush_on_write,
        Level level,
        std::size_t max_message_bytes,
        std::size_t max_line_bytes,
        std::pmr::memory_resource & resource) :
        m_stream(std::move(stream)),
        m_format(details::PmrFormatOptions::from_options(format, resource)),
        m_line_buf(std::max<std::size_t>(32, max_line_bytes), '\0', &resource),
        m_section_buf(std::max<std::size_t>(64, max_message_bytes) + k_file_section_extra_bytes, '\0', &resource),
        m_flush_on_write(flush_on_write)
    {
        this->setLevel(level);
    }
public:
    void write(const Record & record) override
    {
        if (not this->shouldLog(record.m_level)) { return; }

        std::scoped_lock lock {m_mutex};
        const std::string_view line = details::format_record_plain_into(record, m_format, m_line_buf, m_section_buf);
        m_stream.write(line.data(), static_cast<std::streamsize>(line.size()));
        if (m_flush_on_write) { m_stream.flush(); }
    }
    void flush() override
    {
        std::scoped_lock lock {m_mutex};
        m_stream.flush();
    }
private:
    std::mutex m_mutex;
    std::ofstream m_stream;
    details::PmrFormatOptions m_format;
    std::pmr::vector<char> m_line_buf;
    std::pmr::vector<char> m_section_buf;
    bool m_flush_on_write = false;
};

} // namespace

namespace details {

StorageRequirements file_sink_storage_requirements(
    const FileSinkOptions & options,
    std::size_t max_message_bytes,
    std::size_t max_line_bytes) noexcept
{
    StorageRequirements req {};
    req += storage_for_shared<FileSinkImpl>();
    req += PmrFormatOptions::storage_requirements(options.getFormat());
    req += storage_for_vector<char>(std::max<std::size_t>(32, max_line_bytes));
    req += storage_for_vector<char>(std::max<std::size_t>(64, max_message_bytes) + k_file_section_extra_bytes);
    return req;
}

std::expected<std::shared_ptr<Sink>, std::error_code> try_make_file_sink_pmr(
    FileSinkOptions options,
    std::size_t max_message_bytes,
    std::size_t max_line_bytes,
    std::pmr::memory_resource & resource)
{
    if (options.getPath().empty()) {
        return std::unexpected(make_error_code(errc::empty_file_path));
    }

    const std::filesystem::path fs_path = utf8_to_fs_path(options.getPath());
    const std::filesystem::path parent = fs_path.parent_path();
    if (not parent.empty()) {
        std::error_code ec;
        std::filesystem::create_directories(parent, ec);
        if (ec) { return std::unexpected(ec); }
    }

    const std::ios::openmode mode = std::ios::binary | (options.isTruncate() ? std::ios::trunc : std::ios::app);
    std::ofstream stream {fs_path, mode};
    if (not stream.is_open()) {
        if (errno != 0) {
            return std::unexpected(std::error_code {errno, std::generic_category()});
        }
        return std::unexpected(make_error_code(errc::file_open_failed));
    }

    try {
        std::pmr::polymorphic_allocator<FileSinkImpl> alloc {&resource};
        return std::allocate_shared<FileSinkImpl>(
            alloc,
            std::move(stream),
            options.getFormat(),
            options.flushesOnWrite(),
            options.getLevel(),
            max_message_bytes,
            max_line_bytes,
            resource);
    } catch (const std::bad_alloc &) {
        return std::unexpected(make_error_code(errc::out_of_memory));
    }
}

} // namespace details

std::expected<std::shared_ptr<Sink>, std::error_code> try_make_file_sink(
    FileSinkOptions options,
    std::pmr::memory_resource * resource_p)
{
    auto & resource = resource_p ? *resource_p : *std::pmr::get_default_resource();
    return details::try_make_file_sink_pmr(
        std::move(options), k_default_file_message_bytes, k_default_file_line_bytes, resource);
}

} // namespace lcf::log
