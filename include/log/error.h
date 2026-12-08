#pragma once

#include <log/config/macros.h>
#include <log/export.h>

#include <system_error>
#include <type_traits>
#include <utility>

LCF_LOG_EXPORT
namespace lcf::log {

enum class errc : int
{
    ok = 0,
    invalid_queue_capacity,
    invalid_buffer_size,
    empty_file_path,
    file_open_failed,
    out_of_memory,
    unexpected_exception,
};

[[nodiscard]] LCF_LOG_API const std::error_category & log_category() noexcept;

[[nodiscard]] inline std::error_code make_error_code(errc code) noexcept
{ return {std::to_underlying(code), log_category()}; }

} // namespace lcf::log

template <>
struct std::is_error_code_enum<lcf::log::errc> : std::true_type {};
