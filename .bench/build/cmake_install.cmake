# Install script for directory: /Volumes/UserFBWorkspace/questions/FS4B56B1F2B6A3U70544R1211644898080/attempts/20261210T162332276182Z/repo

# Set the install prefix
if(NOT DEFINED CMAKE_INSTALL_PREFIX)
  set(CMAKE_INSTALL_PREFIX "/usr/local")
endif()
string(REGEX REPLACE "/$" "" CMAKE_INSTALL_PREFIX "${CMAKE_INSTALL_PREFIX}")

# Set the install configuration name.
if(NOT DEFINED CMAKE_INSTALL_CONFIG_NAME)
  if(BUILD_TYPE)
    string(REGEX REPLACE "^[^A-Za-z0-9_]+" ""
           CMAKE_INSTALL_CONFIG_NAME "${BUILD_TYPE}")
  else()
    set(CMAKE_INSTALL_CONFIG_NAME "Release")
  endif()
  message(STATUS "Install configuration: \"${CMAKE_INSTALL_CONFIG_NAME}\"")
endif()

# Set the component getting installed.
if(NOT CMAKE_INSTALL_COMPONENT)
  if(COMPONENT)
    message(STATUS "Install component: \"${COMPONENT}\"")
    set(CMAKE_INSTALL_COMPONENT "${COMPONENT}")
  else()
    set(CMAKE_INSTALL_COMPONENT)
  endif()
endif()

# Is this installation the result of a crosscompile?
if(NOT DEFINED CMAKE_CROSSCOMPILING)
  set(CMAKE_CROSSCOMPILING "FALSE")
endif()

# Set path to fallback-tool for dependency-resolution.
if(NOT DEFINED CMAKE_OBJDUMP)
  set(CMAKE_OBJDUMP "/usr/bin/objdump")
endif()

if(CMAKE_INSTALL_COMPONENT STREQUAL "Unspecified" OR NOT CMAKE_INSTALL_COMPONENT)
  file(INSTALL DESTINATION "${CMAKE_INSTALL_PREFIX}/lib" TYPE SHARED_LIBRARY FILES
    "/Volumes/UserFBWorkspace/questions/FS4B56B1F2B6A3U70544R1211644898080/attempts/20261210T162332276182Z/repo/.bench/build/libta-lib.1.4.0.dylib"
    "/Volumes/UserFBWorkspace/questions/FS4B56B1F2B6A3U70544R1211644898080/attempts/20261210T162332276182Z/repo/.bench/build/libta-lib.1.dylib"
    )
  foreach(file
      "$ENV{DESTDIR}${CMAKE_INSTALL_PREFIX}/lib/libta-lib.1.4.0.dylib"
      "$ENV{DESTDIR}${CMAKE_INSTALL_PREFIX}/lib/libta-lib.1.dylib"
      )
    if(EXISTS "${file}" AND
       NOT IS_SYMLINK "${file}")
      if(CMAKE_INSTALL_DO_STRIP)
        execute_process(COMMAND "/usr/bin/strip" -x "${file}")
      endif()
    endif()
  endforeach()
endif()

if(CMAKE_INSTALL_COMPONENT STREQUAL "Unspecified" OR NOT CMAKE_INSTALL_COMPONENT)
  file(INSTALL DESTINATION "${CMAKE_INSTALL_PREFIX}/lib" TYPE SHARED_LIBRARY FILES "/Volumes/UserFBWorkspace/questions/FS4B56B1F2B6A3U70544R1211644898080/attempts/20261210T162332276182Z/repo/.bench/build/libta-lib.dylib")
endif()

if(CMAKE_INSTALL_COMPONENT STREQUAL "Unspecified" OR NOT CMAKE_INSTALL_COMPONENT)
  file(INSTALL DESTINATION "${CMAKE_INSTALL_PREFIX}/lib" TYPE STATIC_LIBRARY FILES "/Volumes/UserFBWorkspace/questions/FS4B56B1F2B6A3U70544R1211644898080/attempts/20261210T162332276182Z/repo/.bench/build/libta-lib.a")
  if(EXISTS "$ENV{DESTDIR}${CMAKE_INSTALL_PREFIX}/lib/libta-lib.a" AND
     NOT IS_SYMLINK "$ENV{DESTDIR}${CMAKE_INSTALL_PREFIX}/lib/libta-lib.a")
    execute_process(COMMAND "/usr/bin/ranlib" "$ENV{DESTDIR}${CMAKE_INSTALL_PREFIX}/lib/libta-lib.a")
  endif()
endif()

if(CMAKE_INSTALL_COMPONENT STREQUAL "Unspecified" OR NOT CMAKE_INSTALL_COMPONENT)
  file(INSTALL DESTINATION "${CMAKE_INSTALL_PREFIX}/include/ta-lib" TYPE FILE FILES
    "/Volumes/UserFBWorkspace/questions/FS4B56B1F2B6A3U70544R1211644898080/attempts/20261210T162332276182Z/repo/include/ta_abstract.h"
    "/Volumes/UserFBWorkspace/questions/FS4B56B1F2B6A3U70544R1211644898080/attempts/20261210T162332276182Z/repo/include/ta_common.h"
    "/Volumes/UserFBWorkspace/questions/FS4B56B1F2B6A3U70544R1211644898080/attempts/20261210T162332276182Z/repo/include/ta_defs.h"
    "/Volumes/UserFBWorkspace/questions/FS4B56B1F2B6A3U70544R1211644898080/attempts/20261210T162332276182Z/repo/include/ta_func.h"
    "/Volumes/UserFBWorkspace/questions/FS4B56B1F2B6A3U70544R1211644898080/attempts/20261210T162332276182Z/repo/include/ta_libc.h"
    )
endif()

if(CMAKE_INSTALL_COMPONENT STREQUAL "Unspecified" OR NOT CMAKE_INSTALL_COMPONENT)
  if(EXISTS "$ENV{DESTDIR}${CMAKE_INSTALL_PREFIX}/lib/cmake/ta-lib/ta-lib-config.cmake")
    file(DIFFERENT _cmake_export_file_changed FILES
         "$ENV{DESTDIR}${CMAKE_INSTALL_PREFIX}/lib/cmake/ta-lib/ta-lib-config.cmake"
         "/Volumes/UserFBWorkspace/questions/FS4B56B1F2B6A3U70544R1211644898080/attempts/20261210T162332276182Z/repo/.bench/build/CMakeFiles/Export/950854c872a18493ceb6d49d2b7fdc06/ta-lib-config.cmake")
    if(_cmake_export_file_changed)
      file(GLOB _cmake_old_config_files "$ENV{DESTDIR}${CMAKE_INSTALL_PREFIX}/lib/cmake/ta-lib/ta-lib-config-*.cmake")
      if(_cmake_old_config_files)
        string(REPLACE ";" ", " _cmake_old_config_files_text "${_cmake_old_config_files}")
        message(STATUS "Old export file \"$ENV{DESTDIR}${CMAKE_INSTALL_PREFIX}/lib/cmake/ta-lib/ta-lib-config.cmake\" will be replaced.  Removing files [${_cmake_old_config_files_text}].")
        unset(_cmake_old_config_files_text)
        file(REMOVE ${_cmake_old_config_files})
      endif()
      unset(_cmake_old_config_files)
    endif()
    unset(_cmake_export_file_changed)
  endif()
  file(INSTALL DESTINATION "${CMAKE_INSTALL_PREFIX}/lib/cmake/ta-lib" TYPE FILE FILES "/Volumes/UserFBWorkspace/questions/FS4B56B1F2B6A3U70544R1211644898080/attempts/20261210T162332276182Z/repo/.bench/build/CMakeFiles/Export/950854c872a18493ceb6d49d2b7fdc06/ta-lib-config.cmake")
  if(CMAKE_INSTALL_CONFIG_NAME MATCHES "^([Rr][Ee][Ll][Ee][Aa][Ss][Ee])$")
    file(INSTALL DESTINATION "${CMAKE_INSTALL_PREFIX}/lib/cmake/ta-lib" TYPE FILE FILES "/Volumes/UserFBWorkspace/questions/FS4B56B1F2B6A3U70544R1211644898080/attempts/20261210T162332276182Z/repo/.bench/build/CMakeFiles/Export/950854c872a18493ceb6d49d2b7fdc06/ta-lib-config-release.cmake")
  endif()
endif()

if(CMAKE_INSTALL_COMPONENT STREQUAL "Unspecified" OR NOT CMAKE_INSTALL_COMPONENT)
  file(INSTALL DESTINATION "${CMAKE_INSTALL_PREFIX}/lib/cmake/ta-lib" TYPE FILE FILES "/Volumes/UserFBWorkspace/questions/FS4B56B1F2B6A3U70544R1211644898080/attempts/20261210T162332276182Z/repo/.bench/build/ta-lib-config-version.cmake")
endif()

if(CMAKE_INSTALL_COMPONENT STREQUAL "Unspecified" OR NOT CMAKE_INSTALL_COMPONENT)
  include("/Volumes/UserFBWorkspace/questions/FS4B56B1F2B6A3U70544R1211644898080/attempts/20261210T162332276182Z/repo/.bench/build/warn-stale-installs.cmake")
endif()

if(CMAKE_INSTALL_COMPONENT STREQUAL "Unspecified" OR NOT CMAKE_INSTALL_COMPONENT)
  file(INSTALL DESTINATION "${CMAKE_INSTALL_PREFIX}/lib/pkgconfig" TYPE FILE FILES "/Volumes/UserFBWorkspace/questions/FS4B56B1F2B6A3U70544R1211644898080/attempts/20261210T162332276182Z/repo/.bench/build/ta-lib.pc")
endif()

string(REPLACE ";" "\n" CMAKE_INSTALL_MANIFEST_CONTENT
       "${CMAKE_INSTALL_MANIFEST_FILES}")
if(CMAKE_INSTALL_LOCAL_ONLY)
  file(WRITE "/Volumes/UserFBWorkspace/questions/FS4B56B1F2B6A3U70544R1211644898080/attempts/20261210T162332276182Z/repo/.bench/build/install_local_manifest.txt"
     "${CMAKE_INSTALL_MANIFEST_CONTENT}")
endif()
if(CMAKE_INSTALL_COMPONENT)
  if(CMAKE_INSTALL_COMPONENT MATCHES "^[a-zA-Z0-9_.+-]+$")
    set(CMAKE_INSTALL_MANIFEST "install_manifest_${CMAKE_INSTALL_COMPONENT}.txt")
  else()
    string(MD5 CMAKE_INST_COMP_HASH "${CMAKE_INSTALL_COMPONENT}")
    set(CMAKE_INSTALL_MANIFEST "install_manifest_${CMAKE_INST_COMP_HASH}.txt")
    unset(CMAKE_INST_COMP_HASH)
  endif()
else()
  set(CMAKE_INSTALL_MANIFEST "install_manifest.txt")
endif()

if(NOT CMAKE_INSTALL_LOCAL_ONLY)
  file(WRITE "/Volumes/UserFBWorkspace/questions/FS4B56B1F2B6A3U70544R1211644898080/attempts/20261210T162332276182Z/repo/.bench/build/${CMAKE_INSTALL_MANIFEST}"
     "${CMAKE_INSTALL_MANIFEST_CONTENT}")
endif()
