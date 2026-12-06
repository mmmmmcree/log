#pragma once

#include <log/config/macros.h>
#include <log/declarations/structs.h>

#include <concepts>

LCF_LOG_EXPORT
namespace lcf::log {

template <typename Wakeable>
concept wakeable_c = requires(Wakeable & wakeable) {
    { wakeable.wake() } noexcept -> std::same_as<void>;
};

template <typename Sink>
concept sink_c = requires(Sink & sink, const Record & record) {
    { sink.write(record) };
    { sink.flush() };
};

} // namespace lcf::log
