#----------------------------------------------------------------
# Generated CMake target import file for configuration "Release".
#----------------------------------------------------------------

# Commands may need to know the format version.
set(CMAKE_IMPORT_FILE_VERSION 1)

# Import target "ta-lib::ta-lib" for configuration "Release"
set_property(TARGET ta-lib::ta-lib APPEND PROPERTY IMPORTED_CONFIGURATIONS RELEASE)
set_target_properties(ta-lib::ta-lib PROPERTIES
  IMPORTED_LOCATION_RELEASE "${_IMPORT_PREFIX}/lib/libta-lib.1.4.0.dylib"
  IMPORTED_SONAME_RELEASE "@rpath/libta-lib.1.dylib"
  )

list(APPEND _cmake_import_check_targets ta-lib::ta-lib )
list(APPEND _cmake_import_check_files_for_ta-lib::ta-lib "${_IMPORT_PREFIX}/lib/libta-lib.1.4.0.dylib" )

# Import target "ta-lib::ta-lib-static" for configuration "Release"
set_property(TARGET ta-lib::ta-lib-static APPEND PROPERTY IMPORTED_CONFIGURATIONS RELEASE)
set_target_properties(ta-lib::ta-lib-static PROPERTIES
  IMPORTED_LINK_INTERFACE_LANGUAGES_RELEASE "C"
  IMPORTED_LOCATION_RELEASE "${_IMPORT_PREFIX}/lib/libta-lib.a"
  )

list(APPEND _cmake_import_check_targets ta-lib::ta-lib-static )
list(APPEND _cmake_import_check_files_for_ta-lib::ta-lib-static "${_IMPORT_PREFIX}/lib/libta-lib.a" )

# Commands beyond this point should not need to know the version.
set(CMAKE_IMPORT_FILE_VERSION)
