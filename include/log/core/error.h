#pragma once

#include <log/config/macros.h>
#include <log/export.h>

#include <system_error>

LCF_LOG_EXPORT
namespace lcf::log {

enum class errc
{
    invalid_queue_capacity = 1,
    invalid_buffer_size,
    empty_file_path,
    file_open_failed,
    out_of_memory,
    unexpected_exception,
};

LCF_LOG_API const std::error_category & error_category() noexcept;

inline std::error_code make_error_code(errc value) noexcept
{
    return {static_cast<int>(value), error_category()};
}

} // namespace lcf::log

namespace std {

template <>
struct is_error_code_enum<lcf::log::errc> : true_type {};

} // namespace std
