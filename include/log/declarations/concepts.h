#pragma once

#include <log/config/macros.h>

#include <concepts>

LCF_LOG_EXPORT
namespace lcf::log {

// Mirrors lcf::async::notify::wakeable_c so any async EventContext / notifier plugs in directly.
template <typename Wakeable>
concept wakeable_c = requires(Wakeable & wakeable) {
    { wakeable.wake() } noexcept -> std::same_as<void>;
};

} // namespace lcf::log
