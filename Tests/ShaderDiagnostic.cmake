# Make a deliberately broken file in the build tree, never in the shipping shader set.
set(path "${CMAKE_CURRENT_BINARY_DIR}/InvalidShader.hlsl")
file(WRITE "${path}" "float4 main() : SV_Target { return MissingSymbol; }")
execute_process(COMMAND "${DXC}" -T ps_6_0 -E main "${path}"
  RESULT_VARIABLE code OUTPUT_VARIABLE out ERROR_VARIABLE err)
if(code EQUAL 0 OR NOT err MATCHES "InvalidShader[.]hlsl[:(]1" OR NOT err MATCHES "MissingSymbol")
  message(FATAL_ERROR "No useful DXC diagnostic: ${code} ${out} ${err}")
endif()
message(STATUS "Expected compiler diagnostic: ${err}")
