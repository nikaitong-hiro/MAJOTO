#pragma once
#include "Physics/PressureSolver.hpp"
#include <functional>

namespace ge::physics {
// A synchronous, full physical step between two geometry changes. Only
// FlowBox constructs the stencil and face ids. A backend may not retain
// any spans or the callback. A false return must leave the fields intact.
struct WindBatch {
    using Index=std::uint32_t;
    struct Grid {
        std::array<int,3> size;
        std::span<float> pressure,before;
        std::array<std::span<float>,3> velocity;
        std::span<const unsigned char> closed;
        std::span<const float> inverse;
    };
    // Every slot represents one unique open MAC face. Several walls may
    // add to that slot. Additions follow the original CPU contact order.
    struct Samples {
        float outerLimit,innerLimit;
        std::span<const float> previousPressure,velocity;
        std::span<float> tendency;
    };
    struct Step {
        float outerInterval,innerInterval,outerScale,innerScale;
        bool last;
    };
    Grid outer{},inner{};
    std::shared_ptr<const PressureSolver::Layout> joins;
    std::array<int,3> low{};
    std::array<float,3> ambient{};
    float edge{},peakSquared{};
    int sweeps{};
    std::vector<Index> wall,mac;
    std::function<Step(Samples)> next;
    // Optional read-only wall accounting for the most recent step. A backend
    // may call finish() on its submission thread, after next() and before
    // the next callback or return. Never store the pointer across next().
    PressureSolver::Reduction* account{};
    WindBatch(const WindBatch&)=delete;
private:
    friend class FlowBox;
    WindBatch()=default;
};
}
