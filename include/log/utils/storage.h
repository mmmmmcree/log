#pragma once

#include <log/config/macros.h>
#include <log/declarations/structs.h>
#include <log/export.h>

#include <concepts>
#include <cstddef>
#include <limits>
#include <type_traits>

LCF_LOG_EXPORT
namespace lcf::log {

class ConsoleSink;
class ConsoleSinkOptions;
class FileSink;
class FileSinkOptions;
class LogOptions;
class Logger;

} // namespace lcf::log

LCF_LOG_EXPORT
namespace lcf::log::utils {

template <typename Value>
requires std::is_object_v<Value>
    and (not std::same_as<std::remove_cv_t<Value>, Logger>)
    and (not std::same_as<std::remove_cv_t<Value>, ConsoleSink>)
    and (not std::same_as<std::remove_cv_t<Value>, FileSink>)
constexpr StorageRequirements storage_requirements_of(std::size_t count = 1u) noexcept
{
    if (not count) { return {}; }
    constexpr std::size_t k_max_size = std::numeric_limits<std::size_t>::max();
    if (count > k_max_size / sizeof(Value)) { return {k_max_size, alignof(Value)}; }
    return {sizeof(Value) * count, alignof(Value)};
}

namespace details {

LCF_LOG_API StorageRequirements logger_storage_requirements(const LogOptions & options) noexcept;
LCF_LOG_API StorageRequirements console_sink_storage_requirements(const ConsoleSinkOptions & console_options) noexcept;
LCF_LOG_API StorageRequirements file_sink_storage_requirements(const FileSinkOptions & file_options) noexcept;

constexpr StorageRequirements container_overhead(std::size_t count) noexcept
{
#if defined(_ITERATOR_DEBUG_LEVEL) && _ITERATOR_DEBUG_LEVEL != 0
    // MSVC allocates a two-pointer iterator proxy per container, even when empty.
    return storage_requirements_of<void *>(2u * count);
#else
    (void)count;
    return {};
#endif
}

} // namespace details

template <typename Target>
requires std::same_as<std::remove_cv_t<Target>, Logger>
inline StorageRequirements storage_requirements_of(const LogOptions & options) noexcept
{ return details::logger_storage_requirements(options); }

template <typename Target>
requires std::same_as<std::remove_cv_t<Target>, ConsoleSink>
inline StorageRequirements storage_requirements_of(const ConsoleSinkOptions & console_options) noexcept
{ return details::console_sink_storage_requirements(console_options); }

template <typename Target>
requires std::same_as<std::remove_cv_t<Target>, FileSink>
inline StorageRequirements storage_requirements_of(const FileSinkOptions & file_options) noexcept
{ return details::file_sink_storage_requirements(file_options); }

} // namespace lcf::log::utils
