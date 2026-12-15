#pragma once

#include <log/config/macros.h>
#include <log/declarations/structs.h>
#include <log/export.h>

#include <concepts>
#include <cstddef>
#include <cstdint>
#include <type_traits>

LCF_LOG_EXPORT
namespace lcf::log {

class ConsoleSink;
class ConsoleSinkOptions;
class FileSink;
class FileSinkOptions;
class LogOptions;
class Logger;

constexpr StorageRequirements operator+(StorageRequirements left, StorageRequirements right) noexcept { return left += right; }

template <typename Value>
requires std::is_object_v<Value>
    and (not std::same_as<std::remove_cv_t<Value>, Logger>)
    and (not std::same_as<std::remove_cv_t<Value>, ConsoleSink>)
    and (not std::same_as<std::remove_cv_t<Value>, FileSink>)
constexpr StorageRequirements storage_requirements_of(std::size_t count = 1u) noexcept
{
    if (not count) { return {}; }
    if (count > SIZE_MAX / sizeof(Value)) { return {SIZE_MAX, alignof(Value)}; }
    return {sizeof(Value) * count, alignof(Value)};
}

template <typename Target>
requires std::same_as<Target, Logger>
StorageRequirements storage_requirements_of(const LogOptions & options) noexcept;

template <typename Target>
requires std::same_as<Target, ConsoleSink>
StorageRequirements storage_requirements_of(const ConsoleSinkOptions & console_options) noexcept;

template <typename Target>
requires std::same_as<Target, FileSink>
StorageRequirements storage_requirements_of(const FileSinkOptions & file_options) noexcept;

template <>
LCF_LOG_API StorageRequirements storage_requirements_of<Logger>(const LogOptions & options) noexcept;

template <>
LCF_LOG_API StorageRequirements storage_requirements_of<ConsoleSink>(const ConsoleSinkOptions & console_options) noexcept;

template <>
LCF_LOG_API StorageRequirements storage_requirements_of<FileSink>(const FileSinkOptions & file_options) noexcept;

namespace details {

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

} // namespace lcf::log
