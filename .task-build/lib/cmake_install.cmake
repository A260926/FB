# Install script for directory: /Volumes/UserFBWorkspace/questions/FS822E26387341U45719/attempts/20261129T172035887285Z/repo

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
  file(INSTALL DESTINATION "${CMAKE_INSTALL_PREFIX}/include/aribcaption" TYPE FILE FILES "/Volumes/UserFBWorkspace/questions/FS822E26387341U45719/attempts/20261129T172035887285Z/repo/.task-build/lib/include/aribcc_config.h")
endif()

if(CMAKE_INSTALL_COMPONENT STREQUAL "Unspecified" OR NOT CMAKE_INSTALL_COMPONENT)
  file(INSTALL DESTINATION "${CMAKE_INSTALL_PREFIX}/include/aribcaption" TYPE FILE FILES
    "/Volumes/UserFBWorkspace/questions/FS822E26387341U45719/attempts/20261129T172035887285Z/repo/include/aribcaption/aribcc_export.h"
    "/Volumes/UserFBWorkspace/questions/FS822E26387341U45719/attempts/20261129T172035887285Z/repo/include/aribcaption/aribcaption.h"
    "/Volumes/UserFBWorkspace/questions/FS822E26387341U45719/attempts/20261129T172035887285Z/repo/include/aribcaption/aribcaption.hpp"
    "/Volumes/UserFBWorkspace/questions/FS822E26387341U45719/attempts/20261129T172035887285Z/repo/include/aribcaption/caption.h"
    "/Volumes/UserFBWorkspace/questions/FS822E26387341U45719/attempts/20261129T172035887285Z/repo/include/aribcaption/caption.hpp"
    "/Volumes/UserFBWorkspace/questions/FS822E26387341U45719/attempts/20261129T172035887285Z/repo/include/aribcaption/color.h"
    "/Volumes/UserFBWorkspace/questions/FS822E26387341U45719/attempts/20261129T172035887285Z/repo/include/aribcaption/color.hpp"
    "/Volumes/UserFBWorkspace/questions/FS822E26387341U45719/attempts/20261129T172035887285Z/repo/include/aribcaption/context.h"
    "/Volumes/UserFBWorkspace/questions/FS822E26387341U45719/attempts/20261129T172035887285Z/repo/include/aribcaption/context.hpp"
    "/Volumes/UserFBWorkspace/questions/FS822E26387341U45719/attempts/20261129T172035887285Z/repo/include/aribcaption/decoder.h"
    "/Volumes/UserFBWorkspace/questions/FS822E26387341U45719/attempts/20261129T172035887285Z/repo/include/aribcaption/decoder.hpp"
    )
endif()

if(CMAKE_INSTALL_COMPONENT STREQUAL "Unspecified" OR NOT CMAKE_INSTALL_COMPONENT)
  file(INSTALL DESTINATION "${CMAKE_INSTALL_PREFIX}/include/aribcaption" TYPE FILE FILES
    "/Volumes/UserFBWorkspace/questions/FS822E26387341U45719/attempts/20261129T172035887285Z/repo/include/aribcaption/aligned_alloc.hpp"
    "/Volumes/UserFBWorkspace/questions/FS822E26387341U45719/attempts/20261129T172035887285Z/repo/include/aribcaption/image.h"
    "/Volumes/UserFBWorkspace/questions/FS822E26387341U45719/attempts/20261129T172035887285Z/repo/include/aribcaption/image.hpp"
    "/Volumes/UserFBWorkspace/questions/FS822E26387341U45719/attempts/20261129T172035887285Z/repo/include/aribcaption/renderer.h"
    "/Volumes/UserFBWorkspace/questions/FS822E26387341U45719/attempts/20261129T172035887285Z/repo/include/aribcaption/renderer.hpp"
    )
endif()

if(CMAKE_INSTALL_COMPONENT STREQUAL "Unspecified" OR NOT CMAKE_INSTALL_COMPONENT)
  file(INSTALL DESTINATION "${CMAKE_INSTALL_PREFIX}/lib" TYPE STATIC_LIBRARY FILES "/Volumes/UserFBWorkspace/questions/FS822E26387341U45719/attempts/20261129T172035887285Z/repo/.task-build/lib/libaribcaption.a")
  if(EXISTS "$ENV{DESTDIR}${CMAKE_INSTALL_PREFIX}/lib/libaribcaption.a" AND
     NOT IS_SYMLINK "$ENV{DESTDIR}${CMAKE_INSTALL_PREFIX}/lib/libaribcaption.a")
    execute_process(COMMAND "/usr/bin/ranlib" "$ENV{DESTDIR}${CMAKE_INSTALL_PREFIX}/lib/libaribcaption.a")
  endif()
endif()

if(CMAKE_INSTALL_COMPONENT STREQUAL "Unspecified" OR NOT CMAKE_INSTALL_COMPONENT)
  if(EXISTS "$ENV{DESTDIR}${CMAKE_INSTALL_PREFIX}/lib/cmake/aribcaption/aribcaption-targets.cmake")
    file(DIFFERENT _cmake_export_file_changed FILES
         "$ENV{DESTDIR}${CMAKE_INSTALL_PREFIX}/lib/cmake/aribcaption/aribcaption-targets.cmake"
         "/Volumes/UserFBWorkspace/questions/FS822E26387341U45719/attempts/20261129T172035887285Z/repo/.task-build/lib/CMakeFiles/Export/512e53a79209b8fd9bcae91ba07514d6/aribcaption-targets.cmake")
    if(_cmake_export_file_changed)
      file(GLOB _cmake_old_config_files "$ENV{DESTDIR}${CMAKE_INSTALL_PREFIX}/lib/cmake/aribcaption/aribcaption-targets-*.cmake")
      if(_cmake_old_config_files)
        string(REPLACE ";" ", " _cmake_old_config_files_text "${_cmake_old_config_files}")
        message(STATUS "Old export file \"$ENV{DESTDIR}${CMAKE_INSTALL_PREFIX}/lib/cmake/aribcaption/aribcaption-targets.cmake\" will be replaced.  Removing files [${_cmake_old_config_files_text}].")
        unset(_cmake_old_config_files_text)
        file(REMOVE ${_cmake_old_config_files})
      endif()
      unset(_cmake_old_config_files)
    endif()
    unset(_cmake_export_file_changed)
  endif()
  file(INSTALL DESTINATION "${CMAKE_INSTALL_PREFIX}/lib/cmake/aribcaption" TYPE FILE FILES "/Volumes/UserFBWorkspace/questions/FS822E26387341U45719/attempts/20261129T172035887285Z/repo/.task-build/lib/CMakeFiles/Export/512e53a79209b8fd9bcae91ba07514d6/aribcaption-targets.cmake")
  if(CMAKE_INSTALL_CONFIG_NAME MATCHES "^([Rr][Ee][Ll][Ee][Aa][Ss][Ee])$")
    file(INSTALL DESTINATION "${CMAKE_INSTALL_PREFIX}/lib/cmake/aribcaption" TYPE FILE FILES "/Volumes/UserFBWorkspace/questions/FS822E26387341U45719/attempts/20261129T172035887285Z/repo/.task-build/lib/CMakeFiles/Export/512e53a79209b8fd9bcae91ba07514d6/aribcaption-targets-release.cmake")
  endif()
endif()

if(CMAKE_INSTALL_COMPONENT STREQUAL "Unspecified" OR NOT CMAKE_INSTALL_COMPONENT)
  file(INSTALL DESTINATION "${CMAKE_INSTALL_PREFIX}/lib/cmake/aribcaption" TYPE FILE FILES
    "/Volumes/UserFBWorkspace/questions/FS822E26387341U45719/attempts/20261129T172035887285Z/repo/.task-build/lib/aribcaption-config.cmake"
    "/Volumes/UserFBWorkspace/questions/FS822E26387341U45719/attempts/20261129T172035887285Z/repo/.task-build/lib/aribcaption-config-version.cmake"
    )
endif()

if(CMAKE_INSTALL_COMPONENT STREQUAL "Unspecified" OR NOT CMAKE_INSTALL_COMPONENT)
  file(INSTALL DESTINATION "${CMAKE_INSTALL_PREFIX}/lib/pkgconfig" TYPE FILE FILES "/Volumes/UserFBWorkspace/questions/FS822E26387341U45719/attempts/20261129T172035887285Z/repo/.task-build/lib/libaribcaption.pc")
endif()

string(REPLACE ";" "\n" CMAKE_INSTALL_MANIFEST_CONTENT
       "${CMAKE_INSTALL_MANIFEST_FILES}")
if(CMAKE_INSTALL_LOCAL_ONLY)
  file(WRITE "/Volumes/UserFBWorkspace/questions/FS822E26387341U45719/attempts/20261129T172035887285Z/repo/.task-build/lib/install_local_manifest.txt"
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
  file(WRITE "/Volumes/UserFBWorkspace/questions/FS822E26387341U45719/attempts/20261129T172035887285Z/repo/.task-build/lib/${CMAKE_INSTALL_MANIFEST}"
     "${CMAKE_INSTALL_MANIFEST_CONTENT}")
endif()
