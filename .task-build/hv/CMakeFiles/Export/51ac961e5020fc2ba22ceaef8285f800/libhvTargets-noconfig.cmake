#----------------------------------------------------------------
# Generated CMake target import file.
#----------------------------------------------------------------

# Commands may need to know the format version.
set(CMAKE_IMPORT_FILE_VERSION 1)

# Import target "libhv::hv_static" for configuration ""
set_property(TARGET libhv::hv_static APPEND PROPERTY IMPORTED_CONFIGURATIONS NOCONFIG)
set_target_properties(libhv::hv_static PROPERTIES
  IMPORTED_LINK_INTERFACE_LANGUAGES_NOCONFIG "C;CXX"
  IMPORTED_LOCATION_NOCONFIG "${_IMPORT_PREFIX}/lib/libhv.a"
  )

list(APPEND _cmake_import_check_targets libhv::hv_static )
list(APPEND _cmake_import_check_files_for_libhv::hv_static "${_IMPORT_PREFIX}/lib/libhv.a" )

# Commands beyond this point should not need to know the version.
set(CMAKE_IMPORT_FILE_VERSION)
