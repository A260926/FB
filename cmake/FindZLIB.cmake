# Local build scaffold: always compile the exact supplied zlib sources.
if(NOT TARGET zlibstatic)
  set(ZLIB_BUILD_STATIC_LIBS ON CACHE BOOL "" FORCE)
  set(ZLIB_BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
  add_subdirectory("${CMAKE_SOURCE_DIR}/src/ext/zlib" "${CMAKE_BINARY_DIR}/src/ext/zlib")
endif()
set(ZLIB_FOUND TRUE)
set(ZLIB_LIBRARY zlibstatic)
set(ZLIB_LIBRARIES zlibstatic)
set(ZLIB_INCLUDE_DIR "${CMAKE_SOURCE_DIR}/src/ext/zlib")
set(ZLIB_INCLUDE_DIRS "${CMAKE_SOURCE_DIR}/src/ext/zlib;${CMAKE_BINARY_DIR}/src/ext/zlib")
file(STRINGS "${CMAKE_SOURCE_DIR}/src/ext/zlib/zlib.h" _task_zlib_version REGEX "^#define ZLIB_VERSION ")
string(REGEX REPLACE ".*\"([^\"]+)\".*" "\\1" ZLIB_VERSION_STRING "${_task_zlib_version}")

# zlib 1.2.8 mistakes modern TargetConditionals.h for classic Mac OS.
# Keep the real POSIX fdopen declaration instead of its legacy NULL macro.
if(APPLE)
  target_compile_definitions(zlibstatic PRIVATE fdopen=fdopen)
endif()
