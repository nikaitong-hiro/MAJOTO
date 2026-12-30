#pragma once
#include "Renderer/Visibility.hpp"
#include <cstdint>
#include <vector>

namespace ge::render {
// Sparse one-ring stencil. Apply to positions after all skinning and contacts.
// The coefficients refer to offsets from centre, so translation cancels.
struct FibreMap {
    struct Row {
        std::uint32_t centre{},begin{},end{};
        bool alongU{};
    };
    struct Edge {
        std::uint32_t neighbour{};
        float coefficient{};
    };
    std::vector<Row> rows;
    std::vector<Edge> edges;
    template<class Position>
    [[nodiscard]] math::Vec3 evaluate(const Row& row,Position&& point)const{
        const auto p=point(row.centre);
        math::Vec3 t{};
        for(auto i=row.begin;i<row.end;++i){
            const auto& e=edges[i];
            t=t+(point(e.neighbour)-p)*e.coefficient;
        }
        return t;
    }
};
// Per connected UV patch, prefer the axis most aligned with rootToTip,
// accumulating evidence by surface area. Omit shared material vertices
// (protectedVertices) and singular patches from the output.
[[nodiscard]] FibreMap fibre_map(std::span<const CoverVertex> geometry,
    std::span<const std::uint32_t> indices,math::Vec3 rootToTip,
    std::span<const std::uint32_t> protectedVertices={});
// Pack a tangent into a single float attribute. Zero means no reliable direction.
[[nodiscard]] float pack_fibre(math::Vec3 direction) noexcept;
}
