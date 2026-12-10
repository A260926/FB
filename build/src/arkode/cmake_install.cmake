# Install script for directory: /Volumes/UserFBWorkspace/questions/FS429B00BD4AAFU70570R1211D4C696670/attempts/20261210T173255197457Z/repo/src/arkode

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
  MESSAGE("
Install ARKODE
")
endif()

if(CMAKE_INSTALL_COMPONENT STREQUAL "Unspecified" OR NOT CMAKE_INSTALL_COMPONENT)
  file(INSTALL DESTINATION "${CMAKE_INSTALL_PREFIX}/lib" TYPE STATIC_LIBRARY FILES "/Volumes/UserFBWorkspace/questions/FS429B00BD4AAFU70570R1211D4C696670/attempts/20261210T173255197457Z/repo/build/src/arkode/libsundials_arkode.a")
  if(EXISTS "$ENV{DESTDIR}${CMAKE_INSTALL_PREFIX}/lib/libsundials_arkode.a" AND
     NOT IS_SYMLINK "$ENV{DESTDIR}${CMAKE_INSTALL_PREFIX}/lib/libsundials_arkode.a")
    execute_process(COMMAND "/usr/bin/ranlib" "$ENV{DESTDIR}${CMAKE_INSTALL_PREFIX}/lib/libsundials_arkode.a")
  endif()
endif()

if(CMAKE_INSTALL_COMPONENT STREQUAL "Unspecified" OR NOT CMAKE_INSTALL_COMPONENT)
  file(INSTALL DESTINATION "${CMAKE_INSTALL_PREFIX}/include/arkode" TYPE FILE FILES
    "/Volumes/UserFBWorkspace/questions/FS429B00BD4AAFU70570R1211D4C696670/attempts/20261210T173255197457Z/repo/include/arkode/arkode.h"
    "/Volumes/UserFBWorkspace/questions/FS429B00BD4AAFU70570R1211D4C696670/attempts/20261210T173255197457Z/repo/include/arkode/arkode_arkstep.h"
    "/Volumes/UserFBWorkspace/questions/FS429B00BD4AAFU70570R1211D4C696670/attempts/20261210T173255197457Z/repo/include/arkode/arkode_bandpre.h"
    "/Volumes/UserFBWorkspace/questions/FS429B00BD4AAFU70570R1211D4C696670/attempts/20261210T173255197457Z/repo/include/arkode/arkode_bbdpre.h"
    "/Volumes/UserFBWorkspace/questions/FS429B00BD4AAFU70570R1211D4C696670/attempts/20261210T173255197457Z/repo/include/arkode/arkode_butcher.h"
    "/Volumes/UserFBWorkspace/questions/FS429B00BD4AAFU70570R1211D4C696670/attempts/20261210T173255197457Z/repo/include/arkode/arkode_butcher_dirk.h"
    "/Volumes/UserFBWorkspace/questions/FS429B00BD4AAFU70570R1211D4C696670/attempts/20261210T173255197457Z/repo/include/arkode/arkode_butcher_erk.h"
    "/Volumes/UserFBWorkspace/questions/FS429B00BD4AAFU70570R1211D4C696670/attempts/20261210T173255197457Z/repo/include/arkode/arkode_erkstep.h"
    "/Volumes/UserFBWorkspace/questions/FS429B00BD4AAFU70570R1211D4C696670/attempts/20261210T173255197457Z/repo/include/arkode/arkode_forcingstep.h"
    "/Volumes/UserFBWorkspace/questions/FS429B00BD4AAFU70570R1211D4C696670/attempts/20261210T173255197457Z/repo/include/arkode/arkode_ls.h"
    "/Volumes/UserFBWorkspace/questions/FS429B00BD4AAFU70570R1211D4C696670/attempts/20261210T173255197457Z/repo/include/arkode/arkode_lsrkstep.h"
    "/Volumes/UserFBWorkspace/questions/FS429B00BD4AAFU70570R1211D4C696670/attempts/20261210T173255197457Z/repo/include/arkode/arkode_mristep.h"
    "/Volumes/UserFBWorkspace/questions/FS429B00BD4AAFU70570R1211D4C696670/attempts/20261210T173255197457Z/repo/include/arkode/arkode_splittingstep.h"
    "/Volumes/UserFBWorkspace/questions/FS429B00BD4AAFU70570R1211D4C696670/attempts/20261210T173255197457Z/repo/include/arkode/arkode_sprk.h"
    "/Volumes/UserFBWorkspace/questions/FS429B00BD4AAFU70570R1211D4C696670/attempts/20261210T173255197457Z/repo/include/arkode/arkode_sprkstep.h"
    )
endif()

string(REPLACE ";" "\n" CMAKE_INSTALL_MANIFEST_CONTENT
       "${CMAKE_INSTALL_MANIFEST_FILES}")
if(CMAKE_INSTALL_LOCAL_ONLY)
  file(WRITE "/Volumes/UserFBWorkspace/questions/FS429B00BD4AAFU70570R1211D4C696670/attempts/20261210T173255197457Z/repo/build/src/arkode/install_local_manifest.txt"
     "${CMAKE_INSTALL_MANIFEST_CONTENT}")
endif()
