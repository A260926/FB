add_executable(record_probe ${CMAKE_CURRENT_SOURCE_DIR}/record_probe.cpp)
set_property(TARGET record_probe PROPERTY CXX_STANDARD 11)
target_link_libraries(record_probe PRIVATE mbsolve-lib solver-cpu)
