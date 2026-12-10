# Install script for directory: /Volumes/UserFBWorkspace/questions/FS429B00BD4AAFU70570R1211D4C696670/attempts/20261210T173255197457Z/repo/src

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

if(NOT CMAKE_INSTALL_LOCAL_ONLY)
  # Include the install script for the subdirectory.
  include("/Volumes/UserFBWorkspace/questions/FS429B00BD4AAFU70570R1211D4C696670/attempts/20261210T173255197457Z/repo/build/src/sundials/cmake_install.cmake")
endif()

if(NOT CMAKE_INSTALL_LOCAL_ONLY)
  # Include the install script for the subdirectory.
  include("/Volumes/UserFBWorkspace/questions/FS429B00BD4AAFU70570R1211D4C696670/attempts/20261210T173255197457Z/repo/build/src/nvector/cmake_install.cmake")
endif()

if(NOT CMAKE_INSTALL_LOCAL_ONLY)
  # Include the install script for the subdirectory.
  include("/Volumes/UserFBWorkspace/questions/FS429B00BD4AAFU70570R1211D4C696670/attempts/20261210T173255197457Z/repo/build/src/sunmatrix/cmake_install.cmake")
endif()

if(NOT CMAKE_INSTALL_LOCAL_ONLY)
  # Include the install script for the subdirectory.
  include("/Volumes/UserFBWorkspace/questions/FS429B00BD4AAFU70570R1211D4C696670/attempts/20261210T173255197457Z/repo/build/src/sunlinsol/cmake_install.cmake")
endif()

if(NOT CMAKE_INSTALL_LOCAL_ONLY)
  # Include the install script for the subdirectory.
  include("/Volumes/UserFBWorkspace/questions/FS429B00BD4AAFU70570R1211D4C696670/attempts/20261210T173255197457Z/repo/build/src/sunnonlinsol/cmake_install.cmake")
endif()

if(NOT CMAKE_INSTALL_LOCAL_ONLY)
  # Include the install script for the subdirectory.
  include("/Volumes/UserFBWorkspace/questions/FS429B00BD4AAFU70570R1211D4C696670/attempts/20261210T173255197457Z/repo/build/src/sunmemory/cmake_install.cmake")
endif()

if(NOT CMAKE_INSTALL_LOCAL_ONLY)
  # Include the install script for the subdirectory.
  include("/Volumes/UserFBWorkspace/questions/FS429B00BD4AAFU70570R1211D4C696670/attempts/20261210T173255197457Z/repo/build/src/sunadaptcontroller/cmake_install.cmake")
endif()

if(NOT CMAKE_INSTALL_LOCAL_ONLY)
  # Include the install script for the subdirectory.
  include("/Volumes/UserFBWorkspace/questions/FS429B00BD4AAFU70570R1211D4C696670/attempts/20261210T173255197457Z/repo/build/src/arkode/cmake_install.cmake")
endif()

string(REPLACE ";" "\n" CMAKE_INSTALL_MANIFEST_CONTENT
       "${CMAKE_INSTALL_MANIFEST_FILES}")
if(CMAKE_INSTALL_LOCAL_ONLY)
  file(WRITE "/Volumes/UserFBWorkspace/questions/FS429B00BD4AAFU70570R1211D4C696670/attempts/20261210T173255197457Z/repo/build/src/install_local_manifest.txt"
     "${CMAKE_INSTALL_MANIFEST_CONTENT}")
endif()
