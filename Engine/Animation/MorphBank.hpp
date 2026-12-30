#pragma once
#include "Core/Math.hpp"
#include <cstdint>
#include <span>
#include <vector>

namespace ge::animation {
struct MorphDelta {
    std::uint32_t index;
    math::Vec3 offset;
};

// Bind-space additive shapes. The mesh owns the rest pose and accumulation
// buffer so several banks can contribute before the same skinning pass.
class MorphBank final {
    std::size_t count_;
    std::vector<MorphDelta> data_;
    std::vector<std::size_t> ends_;
public:
    explicit MorphBank(std::size_t vertexCount);
    void append(std::span<const MorphDelta> channel);
    [[nodiscard]] std::size_t channels() const noexcept {return ends_.size();}
    // Signed weights allow reversing a translation channel. Reject a bad
    // sequence before writing to any part of the destination.
    void accumulate(std::span<const double> weights,std::span<math::Vec3> deltas) const;
};
}
