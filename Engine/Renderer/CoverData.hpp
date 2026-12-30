#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>
namespace ge::render {
using CoverData=std::array<std::vector<float>,3>;
// Content identity for local generated assets. Include the recipe revision,
// the source mesh, cutout and any parameters affecting the projections.
std::uint64_t asset_stamp(std::span<const std::byte> data,std::uint64_t seed=0) noexcept;
std::vector<std::byte> encode_cover(const CoverData&,std::uint64_t key);
std::optional<CoverData> decode_cover(std::span<const std::byte>,std::uint64_t key,std::size_t vertices);
}
