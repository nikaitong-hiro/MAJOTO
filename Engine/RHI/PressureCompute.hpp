#pragma once
#include "Physics/PressureSolver.hpp"

namespace ge::rhi {
// Creation on an unsupported adapter returns an inactive backend with
// diagnostics. Passing false explicitly selects a disabled device for tests.
std::shared_ptr<physics::PressureSolver> createPressureCompute(bool hardware=true,bool wind=false);
}
