# Build integration for the structured progressive-JPEG replay/fuzz harness.
# Included immediately after project(); library targets are resolved when
# generation completes.  Only C/C++ is required, and everything links the
# static libjpeg-turbo built by the main project.
enable_language(CXX)

set(PROGRESSIVE_CORE_SOURCES
  "${CMAKE_SOURCE_DIR}/fuzz/progressive_format.cc"
  "${CMAKE_SOURCE_DIR}/fuzz/progressive_genmut.cc"
  "${CMAKE_SOURCE_DIR}/fuzz/progressive_engine.cc")

# Replay CLI plus the in-tree deterministic test suite (--self-test).
add_executable(progressive_replay
  ${PROGRESSIVE_CORE_SOURCES}
  "${CMAKE_SOURCE_DIR}/fuzz/progressive_replay.cc"
  "${CMAKE_SOURCE_DIR}/task_tests/progressive_test.cc")
target_compile_features(progressive_replay PRIVATE cxx_std_17)
target_include_directories(progressive_replay PRIVATE
  "${CMAKE_SOURCE_DIR}/src" "${CMAKE_BINARY_DIR}")
target_link_libraries(progressive_replay PRIVATE jpeg-static)

# Offline, standalone build of the libFuzzer entry points.  When a real
# libFuzzer is available, compile fuzz/progressive_fuzzer.cc together with the
# core sources and a fuzzing runtime instead of this driver.
add_executable(progressive_fuzzer
  ${PROGRESSIVE_CORE_SOURCES}
  "${CMAKE_SOURCE_DIR}/fuzz/progressive_fuzzer.cc"
  "${CMAKE_SOURCE_DIR}/fuzz/progressive_fuzz_driver.cc")
target_compile_features(progressive_fuzzer PRIVATE cxx_std_17)
target_include_directories(progressive_fuzzer PRIVATE
  "${CMAKE_SOURCE_DIR}/src" "${CMAKE_BINARY_DIR}")
target_link_libraries(progressive_fuzzer PRIVATE jpeg-static)
