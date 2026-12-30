# Prefer the compiler paired with the selected Windows SDK.
cmake_host_system_information(RESULT kits QUERY WINDOWS_REGISTRY
  "HKLM/SOFTWARE/Microsoft/Windows Kits/Installed Roots" VALUE KitsRoot10 VIEW 32)
find_program(DXC_EXECUTABLE NAMES dxc.exe
  HINTS "${kits}/bin/${CMAKE_VS_WINDOWS_TARGET_PLATFORM_VERSION}/x64"
        "C:/Program Files (x86)/Windows Kits/10/bin/${CMAKE_VS_WINDOWS_TARGET_PLATFORM_VERSION}/x64"
  REQUIRED)
message(STATUS "Shader compiler: ${DXC_EXECUTABLE}")
set(shader_dir "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/$<CONFIG>/Shaders")
set(shader_root "${PROJECT_SOURCE_DIR}/Engine/Renderer/Shaders")
set(shader_outputs "")
foreach(name IN ITEMS Bootstrap Scene Shadow Sky Post Globe Terrain)
set(shader_source "${shader_root}/${name}.hlsl")
set(shader_includes "${shader_root}/Frame.hlsli")
if(name STREQUAL "Sky")
  list(APPEND shader_includes "${shader_root}/Solar.hlsli")
endif()
foreach(stage IN ITEMS vs ps)
  if(name STREQUAL "Shadow" AND stage STREQUAL "ps")
    continue()
  endif()
  set(output "${shader_dir}/${name}.${stage}.dxil")
  add_custom_command(OUTPUT "${output}"
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${shader_dir}"
    COMMAND "${DXC_EXECUTABLE}" -T "${stage}_6_0" -E "${stage}Main" -WX
            -Fo "${output}" "${shader_source}"
    DEPENDS "${shader_source}" ${shader_includes} "${DXC_EXECUTABLE}"
    COMMENT "HLSL -> DXIL (${stage}_6_0)"
    VERBATIM)
  list(APPEND shader_outputs "${output}")
endforeach()
endforeach()
add_custom_target(EngineShaders ALL DEPENDS ${shader_outputs})
