# Build integration only; the replay engine and its tests are supplied by the implementation.
# Included immediately after project(); targets are resolved when generation completes.
enable_language(CXX)
file(GLOB progressive_sources CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/fuzz/progressive_*.cc")
add_executable(progressive_replay ${progressive_sources} "${CMAKE_SOURCE_DIR}/task_tests/progressive_test.cc")
target_compile_features(progressive_replay PRIVATE cxx_std_17)
target_include_directories(progressive_replay PRIVATE
  "${CMAKE_SOURCE_DIR}/src" "${CMAKE_SOURCE_DIR}/fuzz" "${CMAKE_BINARY_DIR}")
target_link_libraries(progressive_replay PRIVATE jpeg-static)
