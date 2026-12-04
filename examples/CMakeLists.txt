cmake_minimum_required(VERSION 3.12 FATAL_ERROR)

add_executable(interface_stitch interface_stitch.cpp)
target_link_libraries(interface_stitch PRIVATE OpenVolumeMesh)
set_target_properties(interface_stitch PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/Build/bin")
