# Install script for directory: /Volumes/UserFBWorkspace/questions/FS59DE9A883EA3U70536R1211BB5B42520/attempts/20261210T162912341059Z/repo/examples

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
  include("/Volumes/UserFBWorkspace/questions/FS59DE9A883EA3U70536R1211BB5B42520/attempts/20261210T162912341059Z/repo/build-baseline/examples/utility_functions/cmake_install.cmake")
  include("/Volumes/UserFBWorkspace/questions/FS59DE9A883EA3U70536R1211BB5B42520/attempts/20261210T162912341059Z/repo/build-baseline/examples/frame_iteration/cmake_install.cmake")
  include("/Volumes/UserFBWorkspace/questions/FS59DE9A883EA3U70536R1211BB5B42520/attempts/20261210T162912341059Z/repo/build-baseline/examples/wave_info/cmake_install.cmake")
  include("/Volumes/UserFBWorkspace/questions/FS59DE9A883EA3U70536R1211BB5B42520/attempts/20261210T162912341059Z/repo/build-baseline/examples/wave_iteration/cmake_install.cmake")
  include("/Volumes/UserFBWorkspace/questions/FS59DE9A883EA3U70536R1211BB5B42520/attempts/20261210T162912341059Z/repo/build-baseline/examples/window_plot/cmake_install.cmake")
  include("/Volumes/UserFBWorkspace/questions/FS59DE9A883EA3U70536R1211BB5B42520/attempts/20261210T162912341059Z/repo/build-baseline/examples/window_usage/cmake_install.cmake")
  include("/Volumes/UserFBWorkspace/questions/FS59DE9A883EA3U70536R1211BB5B42520/attempts/20261210T162912341059Z/repo/build-baseline/examples/text_plot/cmake_install.cmake")
  include("/Volumes/UserFBWorkspace/questions/FS59DE9A883EA3U70536R1211BB5B42520/attempts/20261210T162912341059Z/repo/build-baseline/examples/sine_generator/cmake_install.cmake")
  include("/Volumes/UserFBWorkspace/questions/FS59DE9A883EA3U70536R1211BB5B42520/attempts/20261210T162912341059Z/repo/build-baseline/examples/square_generator/cmake_install.cmake")
  include("/Volumes/UserFBWorkspace/questions/FS59DE9A883EA3U70536R1211BB5B42520/attempts/20261210T162912341059Z/repo/build-baseline/examples/triangle_generator/cmake_install.cmake")
  include("/Volumes/UserFBWorkspace/questions/FS59DE9A883EA3U70536R1211BB5B42520/attempts/20261210T162912341059Z/repo/build-baseline/examples/generators/cmake_install.cmake")
  include("/Volumes/UserFBWorkspace/questions/FS59DE9A883EA3U70536R1211BB5B42520/attempts/20261210T162912341059Z/repo/build-baseline/examples/am_modulation/cmake_install.cmake")
  include("/Volumes/UserFBWorkspace/questions/FS59DE9A883EA3U70536R1211BB5B42520/attempts/20261210T162912341059Z/repo/build-baseline/examples/fft_comparison/cmake_install.cmake")
  include("/Volumes/UserFBWorkspace/questions/FS59DE9A883EA3U70536R1211BB5B42520/attempts/20261210T162912341059Z/repo/build-baseline/examples/fft_simple_spectrum/cmake_install.cmake")
  include("/Volumes/UserFBWorkspace/questions/FS59DE9A883EA3U70536R1211BB5B42520/attempts/20261210T162912341059Z/repo/build-baseline/examples/fft_filter/cmake_install.cmake")
  include("/Volumes/UserFBWorkspace/questions/FS59DE9A883EA3U70536R1211BB5B42520/attempts/20261210T162912341059Z/repo/build-baseline/examples/spectrogram/cmake_install.cmake")
  include("/Volumes/UserFBWorkspace/questions/FS59DE9A883EA3U70536R1211BB5B42520/attempts/20261210T162912341059Z/repo/build-baseline/examples/mfcc_calculation/cmake_install.cmake")
  include("/Volumes/UserFBWorkspace/questions/FS59DE9A883EA3U70536R1211BB5B42520/attempts/20261210T162912341059Z/repo/build-baseline/examples/mfcc_file/cmake_install.cmake")
  include("/Volumes/UserFBWorkspace/questions/FS59DE9A883EA3U70536R1211BB5B42520/attempts/20261210T162912341059Z/repo/build-baseline/examples/dtw_path_recovery/cmake_install.cmake")

endif()

string(REPLACE ";" "\n" CMAKE_INSTALL_MANIFEST_CONTENT
       "${CMAKE_INSTALL_MANIFEST_FILES}")
if(CMAKE_INSTALL_LOCAL_ONLY)
  file(WRITE "/Volumes/UserFBWorkspace/questions/FS59DE9A883EA3U70536R1211BB5B42520/attempts/20261210T162912341059Z/repo/build-baseline/examples/install_local_manifest.txt"
     "${CMAKE_INSTALL_MANIFEST_CONTENT}")
endif()
