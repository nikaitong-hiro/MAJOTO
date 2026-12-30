#pragma once
#include "Physics/GasStudy.hpp"
#include <filesystem>
namespace ge::editor {
int gasLab(physics::GasStudy::Project project={},const std::filesystem::path& report={},bool verify=false);
}
