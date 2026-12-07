cmake_minimum_required(VERSION 3.16)
project(deep_volume_workspace LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POLICY_VERSION_MINIMUM 3.10 CACHE STRING "" FORCE)
set(BUILD_TESTING OFF CACHE BOOL "" FORCE)
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
set(PYILMBASE_ENABLE OFF CACHE BOOL "" FORCE)
set(OPENEXR_BUILD_UTILS OFF CACHE BOOL "" FORCE)
set(INSTALL_OPENEXR_EXAMPLES OFF CACHE BOOL "" FORCE)
set(INSTALL_OPENEXR_DOCS OFF CACHE BOOL "" FORCE)
set(OPENEXR_INSTALL_PKG_CONFIG OFF CACHE BOOL "" FORCE)
set(ILMBASE_INSTALL_PKG_CONFIG OFF CACHE BOOL "" FORCE)
list(PREPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
set(ZLIB_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../vendor/zlib")
add_library(task_zlib STATIC
  "${ZLIB_DIR}/adler32.c"
  "${ZLIB_DIR}/compress.c"
  "${ZLIB_DIR}/crc32.c"
  "${ZLIB_DIR}/deflate.c"
  "${ZLIB_DIR}/gzclose.c"
  "${ZLIB_DIR}/gzlib.c"
  "${ZLIB_DIR}/gzread.c"
  "${ZLIB_DIR}/gzwrite.c"
  "${ZLIB_DIR}/infback.c"
  "${ZLIB_DIR}/inffast.c"
  "${ZLIB_DIR}/inflate.c"
  "${ZLIB_DIR}/inftrees.c"
  "${ZLIB_DIR}/trees.c"
  "${ZLIB_DIR}/uncompr.c"
  "${ZLIB_DIR}/zutil.c"
)
target_include_directories(task_zlib PUBLIC "$<BUILD_INTERFACE:${ZLIB_DIR}>")
install(TARGETS task_zlib EXPORT OpenEXR ARCHIVE DESTINATION lib)
if(UNIX)
  target_compile_definitions(task_zlib PRIVATE Z_HAVE_UNISTD_H)
endif()
add_library(ZLIB::ZLIB ALIAS task_zlib)
add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/.." upstream)
add_executable(deep_baseline baseline.cpp)
target_link_libraries(deep_baseline PRIVATE OpenEXR::IlmImfUtil)
if(TASK_TARGET)
  add_executable(deep_target ../task_tests/deep_reduce.cpp)
  target_link_libraries(deep_target PRIVATE OpenEXR::IlmImfUtil)
endif()
