#pragma once

#include <log/config/macros.h>
#include <log/declarations/structs.h>

#include <concepts>

LCF_LOG_EXPORT
namespace lcf::log {

// Concept for any user-provided wake target notified by queued logging.
template <typename Wakeable>
concept wakeable_c = requires(Wakeable & wakeable) {
    { wakeable.wake() } noexcept -> std::same_as<void>;
};

// Concept for any sink type accepted by AnySink / Logger without requiring inheritance.
template <typename Sink>
concept sink_c = requires(Sink & sink, const Record & record) {
    { sink.write(record) };
    { sink.flush() };
};

} // namespace lcf::log
