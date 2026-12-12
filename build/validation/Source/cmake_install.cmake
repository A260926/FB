# Install script for directory: /Volumes/UserFBWorkspace/questions/FS893CE199AB2EU70492R12123B154A8E0/attempts/20261211T164214691647Z/repo/Source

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
  # Include the install script for each subdirectory.
  include("/Volumes/UserFBWorkspace/questions/FS893CE199AB2EU70492R12123B154A8E0/attempts/20261211T164214691647Z/repo/build/validation/Source/Helpers/cmake_install.cmake")
  include("/Volumes/UserFBWorkspace/questions/FS893CE199AB2EU70492R12123B154A8E0/attempts/20261211T164214691647Z/repo/build/validation/Source/Kernels/cmake_install.cmake")
  include("/Volumes/UserFBWorkspace/questions/FS893CE199AB2EU70492R12123B154A8E0/attempts/20261211T164214691647Z/repo/build/validation/Source/Settings/cmake_install.cmake")
  include("/Volumes/UserFBWorkspace/questions/FS893CE199AB2EU70492R12123B154A8E0/attempts/20261211T164214691647Z/repo/build/validation/Source/Coordinate/cmake_install.cmake")
  include("/Volumes/UserFBWorkspace/questions/FS893CE199AB2EU70492R12123B154A8E0/attempts/20261211T164214691647Z/repo/build/validation/Source/Grid/cmake_install.cmake")
  include("/Volumes/UserFBWorkspace/questions/FS893CE199AB2EU70492R12123B154A8E0/attempts/20261211T164214691647Z/repo/build/validation/Source/Layout/cmake_install.cmake")
  include("/Volumes/UserFBWorkspace/questions/FS893CE199AB2EU70492R12123B154A8E0/attempts/20261211T164214691647Z/repo/build/validation/Source/File-Management/cmake_install.cmake")
  include("/Volumes/UserFBWorkspace/questions/FS893CE199AB2EU70492R12123B154A8E0/attempts/20261211T164214691647Z/repo/build/validation/Source/Scheme/cmake_install.cmake")
  include("/Volumes/UserFBWorkspace/questions/FS893CE199AB2EU70492R12123B154A8E0/attempts/20261211T164214691647Z/repo/build/validation/Source/Tools/cmake_install.cmake")
  include("/Volumes/UserFBWorkspace/questions/FS893CE199AB2EU70492R12123B154A8E0/attempts/20261211T164214691647Z/repo/build/validation/Source/UnitTests/cmake_install.cmake")

endif()

string(REPLACE ";" "\n" CMAKE_INSTALL_MANIFEST_CONTENT
       "${CMAKE_INSTALL_MANIFEST_FILES}")
if(CMAKE_INSTALL_LOCAL_ONLY)
  file(WRITE "/Volumes/UserFBWorkspace/questions/FS893CE199AB2EU70492R12123B154A8E0/attempts/20261211T164214691647Z/repo/build/validation/Source/install_local_manifest.txt"
     "${CMAKE_INSTALL_MANIFEST_CONTENT}")
endif()
