#pragma once
#include <cstdint>
#include <span>

namespace ge::render {
// RGBA8, matching dimensions and pixel order. Alpha may store per-pass masks.
struct TemporalChange {
    std::uint64_t jumps{}, reversals{}, absoluteRgb{};
    unsigned peak{};
};
// Supply an empty first image for the first pair. A reversal is a large
// change on both edges of a triple, with a return close to its first colour.
[[nodiscard]] TemporalChange temporal_change(std::span<const std::uint8_t> first,
    std::span<const std::uint8_t> middle, std::span<const std::uint8_t> last,
    unsigned jump=72, unsigned returnLimit=12);
}
