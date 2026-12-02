# Install script for directory: /Volumes/UserFBWorkspace/questions/FS37EFB8E802B1U54437/attempts/20261202T172435845318Z/repo/src/ptex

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
  file(INSTALL DESTINATION "${CMAKE_INSTALL_PREFIX}/lib" TYPE STATIC_LIBRARY MESSAGE_LAZY FILES "/Volumes/UserFBWorkspace/questions/FS37EFB8E802B1U54437/attempts/20261202T172435845318Z/repo/.task-build/src/ptex/libPtex.a")
  if(EXISTS "$ENV{DESTDIR}${CMAKE_INSTALL_PREFIX}/lib/libPtex.a" AND
     NOT IS_SYMLINK "$ENV{DESTDIR}${CMAKE_INSTALL_PREFIX}/lib/libPtex.a")
    execute_process(COMMAND "/usr/bin/ranlib" "$ENV{DESTDIR}${CMAKE_INSTALL_PREFIX}/lib/libPtex.a")
  endif()
endif()

if(CMAKE_INSTALL_COMPONENT STREQUAL "Unspecified" OR NOT CMAKE_INSTALL_COMPONENT)
  include("/Volumes/UserFBWorkspace/questions/FS37EFB8E802B1U54437/attempts/20261202T172435845318Z/repo/.task-build/src/ptex/CMakeFiles/Ptex_static.dir/install-cxx-module-bmi-Release.cmake" OPTIONAL)
endif()

if(CMAKE_INSTALL_COMPONENT STREQUAL "devel" OR NOT CMAKE_INSTALL_COMPONENT)
  file(INSTALL DESTINATION "${CMAKE_INSTALL_PREFIX}/include" TYPE FILE MESSAGE_LAZY FILES
    "/Volumes/UserFBWorkspace/questions/FS37EFB8E802B1U54437/attempts/20261202T172435845318Z/repo/src/ptex/PtexExports.h"
    "/Volumes/UserFBWorkspace/questions/FS37EFB8E802B1U54437/attempts/20261202T172435845318Z/repo/src/ptex/PtexHalf.h"
    "/Volumes/UserFBWorkspace/questions/FS37EFB8E802B1U54437/attempts/20261202T172435845318Z/repo/src/ptex/PtexInt.h"
    "/Volumes/UserFBWorkspace/questions/FS37EFB8E802B1U54437/attempts/20261202T172435845318Z/repo/src/ptex/PtexPlatform.h"
    "/Volumes/UserFBWorkspace/questions/FS37EFB8E802B1U54437/attempts/20261202T172435845318Z/repo/src/ptex/Ptexture.h"
    "/Volumes/UserFBWorkspace/questions/FS37EFB8E802B1U54437/attempts/20261202T172435845318Z/repo/src/ptex/PtexUtils.h"
    "/Volumes/UserFBWorkspace/questions/FS37EFB8E802B1U54437/attempts/20261202T172435845318Z/repo/src/ptex/PtexVersion.h"
    )
endif()

string(REPLACE ";" "\n" CMAKE_INSTALL_MANIFEST_CONTENT
       "${CMAKE_INSTALL_MANIFEST_FILES}")
if(CMAKE_INSTALL_LOCAL_ONLY)
  file(WRITE "/Volumes/UserFBWorkspace/questions/FS37EFB8E802B1U54437/attempts/20261202T172435845318Z/repo/.task-build/src/ptex/install_local_manifest.txt"
     "${CMAKE_INSTALL_MANIFEST_CONTENT}")
endif()
