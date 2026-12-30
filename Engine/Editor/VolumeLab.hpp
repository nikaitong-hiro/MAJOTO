#pragma once
#include "Physics/VolumeStudy.hpp"
#include <filesystem>
namespace ge::editor {
enum class GridRun { none, coarse, split, model, wide, outer };
int volumeLab(physics::VolumeStudy::Project project={},const std::filesystem::path& report={},bool verify=false,bool analyze=false,bool detail=false,int wake=0,GridRun grid=GridRun::none);
}
