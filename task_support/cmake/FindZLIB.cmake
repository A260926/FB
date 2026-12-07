# Bind the real vendored zlib target instead of searching the host.
set(ZLIB_FOUND TRUE)
set(ZLIB_VERSION_STRING 1.3.1)
set(ZLIB_INCLUDE_DIRS "${CMAKE_CURRENT_LIST_DIR}/../../vendor/zlib")
set(ZLIB_LIBRARIES ZLIB::ZLIB)
