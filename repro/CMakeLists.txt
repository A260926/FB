cmake_minimum_required(VERSION 3.15)
project(mpeg2_local C)
find_package(Threads REQUIRED)
set(base ../libmpeg2)
set(core ${base}/alloc.c ${base}/header.c ${base}/decode.c ${base}/slice.c ${base}/motion_comp.c ${base}/idct.c ${base}/cpu_accel.c ${base}/cpu_state.c)
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../libmpeg2/slice_workers.c")
 list(APPEND core ${base}/slice_workers.c)
endif()
add_library(mpeg2_local STATIC ${core})
target_include_directories(mpeg2_local PUBLIC ../include ../libmpeg2 .)
target_link_libraries(mpeg2_local PUBLIC Threads::Threads)
# Test-only read-only observation points and bounded scheduling
# handshakes in libmpeg2/slice_workers.c (tests/slice_workers_cases.c).
# Ordinary library builds (e.g. the autotools build) do not define this
# and never expose the sw_test_* entry points.
target_compile_definitions(mpeg2_local PRIVATE SW_SLICE_WORKERS_TEST=1)
add_executable(baseline baseline.c)
target_link_libraries(baseline PRIVATE mpeg2_local)
