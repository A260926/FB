# Install script for directory: /Volumes/UserFBWorkspace/questions/FS429B00BD4AAFU70570R1211D4C696670/attempts/20261210T173255197457Z/repo/src/sundials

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
Install shared components
")
endif()

if(CMAKE_INSTALL_COMPONENT STREQUAL "Unspecified" OR NOT CMAKE_INSTALL_COMPONENT)
  file(INSTALL DESTINATION "${CMAKE_INSTALL_PREFIX}/lib" TYPE STATIC_LIBRARY FILES "/Volumes/UserFBWorkspace/questions/FS429B00BD4AAFU70570R1211D4C696670/attempts/20261210T173255197457Z/repo/build/src/sundials/libsundials_core.a")
  if(EXISTS "$ENV{DESTDIR}${CMAKE_INSTALL_PREFIX}/lib/libsundials_core.a" AND
     NOT IS_SYMLINK "$ENV{DESTDIR}${CMAKE_INSTALL_PREFIX}/lib/libsundials_core.a")
    execute_process(COMMAND "/usr/bin/ranlib" "$ENV{DESTDIR}${CMAKE_INSTALL_PREFIX}/lib/libsundials_core.a")
  endif()
endif()

if(CMAKE_INSTALL_COMPONENT STREQUAL "Unspecified" OR NOT CMAKE_INSTALL_COMPONENT)
  file(INSTALL DESTINATION "${CMAKE_INSTALL_PREFIX}/include/sundials" TYPE FILE FILES
    "/Volumes/UserFBWorkspace/questions/FS429B00BD4AAFU70570R1211D4C696670/attempts/20261210T173255197457Z/repo/include/sundials/sundials_adaptcontroller.h"
    "/Volumes/UserFBWorkspace/questions/FS429B00BD4AAFU70570R1211D4C696670/attempts/20261210T173255197457Z/repo/include/sundials/sundials_band.h"
    "/Volumes/UserFBWorkspace/questions/FS429B00BD4AAFU70570R1211D4C696670/attempts/20261210T173255197457Z/repo/include/sundials/sundials_base.hpp"
    "/Volumes/UserFBWorkspace/questions/FS429B00BD4AAFU70570R1211D4C696670/attempts/20261210T173255197457Z/repo/include/sundials/sundials_context.h"
    "/Volumes/UserFBWorkspace/questions/FS429B00BD4AAFU70570R1211D4C696670/attempts/20261210T173255197457Z/repo/include/sundials/sundials_context.hpp"
    "/Volumes/UserFBWorkspace/questions/FS429B00BD4AAFU70570R1211D4C696670/attempts/20261210T173255197457Z/repo/include/sundials/sundials_convertibleto.hpp"
    "/Volumes/UserFBWorkspace/questions/FS429B00BD4AAFU70570R1211D4C696670/attempts/20261210T173255197457Z/repo/include/sundials/sundials_core.h"
    "/Volumes/UserFBWorkspace/questions/FS429B00BD4AAFU70570R1211D4C696670/attempts/20261210T173255197457Z/repo/include/sundials/sundials_core.hpp"
    "/Volumes/UserFBWorkspace/questions/FS429B00BD4AAFU70570R1211D4C696670/attempts/20261210T173255197457Z/repo/include/sundials/sundials_dense.h"
    "/Volumes/UserFBWorkspace/questions/FS429B00BD4AAFU70570R1211D4C696670/attempts/20261210T173255197457Z/repo/include/sundials/sundials_direct.h"
    "/Volumes/UserFBWorkspace/questions/FS429B00BD4AAFU70570R1211D4C696670/attempts/20261210T173255197457Z/repo/include/sundials/sundials_errors.h"
    "/Volumes/UserFBWorkspace/questions/FS429B00BD4AAFU70570R1211D4C696670/attempts/20261210T173255197457Z/repo/include/sundials/sundials_futils.h"
    "/Volumes/UserFBWorkspace/questions/FS429B00BD4AAFU70570R1211D4C696670/attempts/20261210T173255197457Z/repo/include/sundials/sundials_iterative.h"
    "/Volumes/UserFBWorkspace/questions/FS429B00BD4AAFU70570R1211D4C696670/attempts/20261210T173255197457Z/repo/include/sundials/sundials_linearsolver.h"
    "/Volumes/UserFBWorkspace/questions/FS429B00BD4AAFU70570R1211D4C696670/attempts/20261210T173255197457Z/repo/include/sundials/sundials_linearsolver.hpp"
    "/Volumes/UserFBWorkspace/questions/FS429B00BD4AAFU70570R1211D4C696670/attempts/20261210T173255197457Z/repo/include/sundials/sundials_logger.h"
    "/Volumes/UserFBWorkspace/questions/FS429B00BD4AAFU70570R1211D4C696670/attempts/20261210T173255197457Z/repo/include/sundials/sundials_math.h"
    "/Volumes/UserFBWorkspace/questions/FS429B00BD4AAFU70570R1211D4C696670/attempts/20261210T173255197457Z/repo/include/sundials/sundials_matrix.h"
    "/Volumes/UserFBWorkspace/questions/FS429B00BD4AAFU70570R1211D4C696670/attempts/20261210T173255197457Z/repo/include/sundials/sundials_matrix.hpp"
    "/Volumes/UserFBWorkspace/questions/FS429B00BD4AAFU70570R1211D4C696670/attempts/20261210T173255197457Z/repo/include/sundials/sundials_memory.h"
    "/Volumes/UserFBWorkspace/questions/FS429B00BD4AAFU70570R1211D4C696670/attempts/20261210T173255197457Z/repo/include/sundials/sundials_memory.hpp"
    "/Volumes/UserFBWorkspace/questions/FS429B00BD4AAFU70570R1211D4C696670/attempts/20261210T173255197457Z/repo/include/sundials/sundials_mpi_types.h"
    "/Volumes/UserFBWorkspace/questions/FS429B00BD4AAFU70570R1211D4C696670/attempts/20261210T173255197457Z/repo/include/sundials/sundials_nonlinearsolver.h"
    "/Volumes/UserFBWorkspace/questions/FS429B00BD4AAFU70570R1211D4C696670/attempts/20261210T173255197457Z/repo/include/sundials/sundials_nonlinearsolver.hpp"
    "/Volumes/UserFBWorkspace/questions/FS429B00BD4AAFU70570R1211D4C696670/attempts/20261210T173255197457Z/repo/include/sundials/sundials_nvector.h"
    "/Volumes/UserFBWorkspace/questions/FS429B00BD4AAFU70570R1211D4C696670/attempts/20261210T173255197457Z/repo/include/sundials/sundials_nvector.hpp"
    "/Volumes/UserFBWorkspace/questions/FS429B00BD4AAFU70570R1211D4C696670/attempts/20261210T173255197457Z/repo/include/sundials/sundials_profiler.h"
    "/Volumes/UserFBWorkspace/questions/FS429B00BD4AAFU70570R1211D4C696670/attempts/20261210T173255197457Z/repo/include/sundials/sundials_profiler.hpp"
    "/Volumes/UserFBWorkspace/questions/FS429B00BD4AAFU70570R1211D4C696670/attempts/20261210T173255197457Z/repo/include/sundials/sundials_stepper.h"
    "/Volumes/UserFBWorkspace/questions/FS429B00BD4AAFU70570R1211D4C696670/attempts/20261210T173255197457Z/repo/include/sundials/sundials_types_deprecated.h"
    "/Volumes/UserFBWorkspace/questions/FS429B00BD4AAFU70570R1211D4C696670/attempts/20261210T173255197457Z/repo/include/sundials/sundials_types.h"
    "/Volumes/UserFBWorkspace/questions/FS429B00BD4AAFU70570R1211D4C696670/attempts/20261210T173255197457Z/repo/include/sundials/sundials_version.h"
    )
endif()

if(CMAKE_INSTALL_COMPONENT STREQUAL "Unspecified" OR NOT CMAKE_INSTALL_COMPONENT)
  file(INSTALL DESTINATION "${CMAKE_INSTALL_PREFIX}/include/sundials/priv" TYPE FILE FILES
    "/Volumes/UserFBWorkspace/questions/FS429B00BD4AAFU70570R1211D4C696670/attempts/20261210T173255197457Z/repo/include/sundials/priv/sundials_context_impl.h"
    "/Volumes/UserFBWorkspace/questions/FS429B00BD4AAFU70570R1211D4C696670/attempts/20261210T173255197457Z/repo/include/sundials/priv/sundials_errors_impl.h"
    )
endif()

string(REPLACE ";" "\n" CMAKE_INSTALL_MANIFEST_CONTENT
       "${CMAKE_INSTALL_MANIFEST_FILES}")
if(CMAKE_INSTALL_LOCAL_ONLY)
  file(WRITE "/Volumes/UserFBWorkspace/questions/FS429B00BD4AAFU70570R1211D4C696670/attempts/20261210T173255197457Z/repo/build/src/sundials/install_local_manifest.txt"
     "${CMAKE_INSTALL_MANIFEST_CONTENT}")
endif()
