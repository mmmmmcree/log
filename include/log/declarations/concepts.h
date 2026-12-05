#pragma once

#include <log/config/macros.h>
#include <log/declarations/enums.h>

#include <array>
#include <concepts>
#include <cstddef>
#include <type_traits>

LCF_LOG_EXPORT
namespace lcf::log {

struct Rgb;
struct ColorStyle;

// Mirrors lcf::async::notify::wakeable_c so any async EventContext / notifier plugs in directly.
template <typename Wakeable>
concept wakeable_c = requires(Wakeable & wakeable) {
    { wakeable.wake() } noexcept -> std::same_as<void>;
};

namespace details {

template <typename T>
struct is_rgb_array : std::false_type {};

template <std::size_t N>
struct is_rgb_array<std::array<Rgb, N>> : std::bool_constant<(N > 0)> {};

} // namespace details

template <typename Style>
concept color_style_c = std::same_as<std::remove_cv_t<Style>, ColorStyle>
    or std::same_as<std::remove_cv_t<Style>, TextStyle>
    or std::same_as<std::remove_cv_t<Style>, Rgb>
    or details::is_rgb_array<std::remove_cv_t<Style>>::value;

} // namespace lcf::log
