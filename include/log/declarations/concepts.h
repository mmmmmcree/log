#pragma once

#include <log/config/macros.h>

#include <concepts>

LCF_LOG_EXPORT
namespace lcf::log {

// Concept for any user-provided wake target notified by queued logging.
template <typename Wakeable>
concept wakeable_c = requires(Wakeable & wakeable) {
    { wakeable.wake() } noexcept -> std::same_as<void>;
};

} // namespace lcf::log
