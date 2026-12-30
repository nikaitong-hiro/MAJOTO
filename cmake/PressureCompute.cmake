# Optional Direct3D pressure backend. No graphics dependency in FlowBox
# or the portable standalone build. The shaders are embedded in the library.
function(majoto_pressure_backend flow root)
    if(NOT WIN32)
        message(FATAL_ERROR "MAJOTO_PRESSURE_D3D12 requires Windows")
    endif()
    if(NOT DXC_EXECUTABLE)
        find_program(DXC_EXECUTABLE NAMES dxc.exe HINTS
            "C:/Program Files (x86)/Windows Kits/10/bin/${CMAKE_VS_WINDOWS_TARGET_PLATFORM_VERSION}/x64" REQUIRED)
    endif()
    set(folder "${root}/Engine/Backends/D3D12")
    add_library(MajotoPressureCompute STATIC "${folder}/Pressure.cpp")
    target_include_directories(MajotoPressureCompute PUBLIC "${root}/Engine" PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/$<CONFIG>")
    target_compile_features(MajotoPressureCompute PUBLIC cxx_std_20)
    target_compile_definitions(MajotoPressureCompute PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
    target_link_libraries(MajotoPressureCompute PRIVATE dxgi d3d12)
    foreach(entry IN ITEMS iterate restrictRhs prolongRhs prepare scatter)
        set(output "${CMAKE_CURRENT_BINARY_DIR}/$<CONFIG>/Pressure_${entry}.hpp")
        add_custom_command(OUTPUT "${output}"
            COMMAND "${CMAKE_COMMAND}" -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/$<CONFIG>"
            COMMAND "${DXC_EXECUTABLE}" -T cs_6_2 -E "${entry}" -Gis -denorm preserve -WX
                    -Fh "${output}" -Vn "pressure_${entry}" "${folder}/Pressure.hlsl"
            DEPENDS "${folder}/Pressure.hlsl" "${DXC_EXECUTABLE}" VERBATIM)
        target_sources(MajotoPressureCompute PRIVATE "${output}")
    endforeach()
    foreach(entry IN ITEMS derivative contacts transport divergence correctVelocity peakVelocity interfaceFaces mergeCells)
        set(output "${CMAKE_CURRENT_BINARY_DIR}/$<CONFIG>/Wind_${entry}.hpp")
        add_custom_command(OUTPUT "${output}"
            COMMAND "${CMAKE_COMMAND}" -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/$<CONFIG>"
            COMMAND "${DXC_EXECUTABLE}" -T cs_6_2 -E "${entry}" -Gis -denorm preserve -WX
                    -Fh "${output}" -Vn "wind_${entry}" "${folder}/Wind.hlsl"
            DEPENDS "${folder}/Wind.hlsl" "${DXC_EXECUTABLE}" VERBATIM)
        target_sources(MajotoPressureCompute PRIVATE "${output}")
    endforeach()
    if(BUILD_TESTING)
        add_executable(PressureComputeTest "${root}/Tests/PressureComputeTest.cpp")
        target_link_libraries(PressureComputeTest PRIVATE ${flow} MajotoPressureCompute d3d12)
        target_compile_definitions(PressureComputeTest PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
        add_test(NAME Physics.PressureCompute COMMAND PressureComputeTest)
        set_tests_properties(Physics.PressureCompute PROPERTIES LABELS GPU SKIP_RETURN_CODE 77 RUN_SERIAL TRUE)
    endif()
endfunction()
