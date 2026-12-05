# Install script for directory: /Volumes/UserFBWorkspace/questions/FS0E8292B9D6BBU68543R12064195DE100/attempts/20261205T160600274150Z/repo

# Set the install prefix
if(NOT DEFINED CMAKE_INSTALL_PREFIX)
  set(CMAKE_INSTALL_PREFIX "/opt/libjpeg-turbo")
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
  include("/Volumes/UserFBWorkspace/questions/FS0E8292B9D6BBU68543R12064195DE100/attempts/20261205T160600274150Z/repo/.task-build/src/md5/cmake_install.cmake")
endif()

if(CMAKE_INSTALL_COMPONENT STREQUAL "lib" OR NOT CMAKE_INSTALL_COMPONENT)
  file(INSTALL DESTINATION "${CMAKE_INSTALL_PREFIX}/lib" TYPE STATIC_LIBRARY FILES "/Volumes/UserFBWorkspace/questions/FS0E8292B9D6BBU68543R12064195DE100/attempts/20261205T160600274150Z/repo/.task-build/libjpeg.a")
  if(EXISTS "$ENV{DESTDIR}${CMAKE_INSTALL_PREFIX}/lib/libjpeg.a" AND
     NOT IS_SYMLINK "$ENV{DESTDIR}${CMAKE_INSTALL_PREFIX}/lib/libjpeg.a")
    execute_process(COMMAND "/usr/bin/ranlib" "$ENV{DESTDIR}${CMAKE_INSTALL_PREFIX}/lib/libjpeg.a")
  endif()
endif()

if(CMAKE_INSTALL_COMPONENT STREQUAL "bin" OR NOT CMAKE_INSTALL_COMPONENT)
  file(INSTALL DESTINATION "${CMAKE_INSTALL_PREFIX}/bin" TYPE PROGRAM RENAME "cjpeg" FILES "/Volumes/UserFBWorkspace/questions/FS0E8292B9D6BBU68543R12064195DE100/attempts/20261205T160600274150Z/repo/.task-build/cjpeg-static")
endif()

if(CMAKE_INSTALL_COMPONENT STREQUAL "bin" OR NOT CMAKE_INSTALL_COMPONENT)
  file(INSTALL DESTINATION "${CMAKE_INSTALL_PREFIX}/bin" TYPE PROGRAM RENAME "djpeg" FILES "/Volumes/UserFBWorkspace/questions/FS0E8292B9D6BBU68543R12064195DE100/attempts/20261205T160600274150Z/repo/.task-build/djpeg-static")
endif()

if(CMAKE_INSTALL_COMPONENT STREQUAL "bin" OR NOT CMAKE_INSTALL_COMPONENT)
  file(INSTALL DESTINATION "${CMAKE_INSTALL_PREFIX}/bin" TYPE PROGRAM RENAME "jpegtran" FILES "/Volumes/UserFBWorkspace/questions/FS0E8292B9D6BBU68543R12064195DE100/attempts/20261205T160600274150Z/repo/.task-build/jpegtran-static")
endif()

if(CMAKE_INSTALL_COMPONENT STREQUAL "bin" OR NOT CMAKE_INSTALL_COMPONENT)
  file(INSTALL DESTINATION "${CMAKE_INSTALL_PREFIX}/bin" TYPE EXECUTABLE FILES "/Volumes/UserFBWorkspace/questions/FS0E8292B9D6BBU68543R12064195DE100/attempts/20261205T160600274150Z/repo/.task-build/rdjpgcom")
  if(EXISTS "$ENV{DESTDIR}${CMAKE_INSTALL_PREFIX}/bin/rdjpgcom" AND
     NOT IS_SYMLINK "$ENV{DESTDIR}${CMAKE_INSTALL_PREFIX}/bin/rdjpgcom")
    if(CMAKE_INSTALL_DO_STRIP)
      execute_process(COMMAND "/usr/bin/strip" -u -r "$ENV{DESTDIR}${CMAKE_INSTALL_PREFIX}/bin/rdjpgcom")
    endif()
  endif()
endif()

if(CMAKE_INSTALL_COMPONENT STREQUAL "bin" OR NOT CMAKE_INSTALL_COMPONENT)
  file(INSTALL DESTINATION "${CMAKE_INSTALL_PREFIX}/bin" TYPE EXECUTABLE FILES "/Volumes/UserFBWorkspace/questions/FS0E8292B9D6BBU68543R12064195DE100/attempts/20261205T160600274150Z/repo/.task-build/wrjpgcom")
  if(EXISTS "$ENV{DESTDIR}${CMAKE_INSTALL_PREFIX}/bin/wrjpgcom" AND
     NOT IS_SYMLINK "$ENV{DESTDIR}${CMAKE_INSTALL_PREFIX}/bin/wrjpgcom")
    if(CMAKE_INSTALL_DO_STRIP)
      execute_process(COMMAND "/usr/bin/strip" -u -r "$ENV{DESTDIR}${CMAKE_INSTALL_PREFIX}/bin/wrjpgcom")
    endif()
  endif()
endif()

if(CMAKE_INSTALL_COMPONENT STREQUAL "doc" OR NOT CMAKE_INSTALL_COMPONENT)
  file(INSTALL DESTINATION "${CMAKE_INSTALL_PREFIX}/doc" TYPE FILE FILES
    "/Volumes/UserFBWorkspace/questions/FS0E8292B9D6BBU68543R12064195DE100/attempts/20261205T160600274150Z/repo/README.ijg"
    "/Volumes/UserFBWorkspace/questions/FS0E8292B9D6BBU68543R12064195DE100/attempts/20261205T160600274150Z/repo/README.md"
    "/Volumes/UserFBWorkspace/questions/FS0E8292B9D6BBU68543R12064195DE100/attempts/20261205T160600274150Z/repo/src/example.c"
    "/Volumes/UserFBWorkspace/questions/FS0E8292B9D6BBU68543R12064195DE100/attempts/20261205T160600274150Z/repo/src/tjcomp.c"
    "/Volumes/UserFBWorkspace/questions/FS0E8292B9D6BBU68543R12064195DE100/attempts/20261205T160600274150Z/repo/src/tjdecomp.c"
    "/Volumes/UserFBWorkspace/questions/FS0E8292B9D6BBU68543R12064195DE100/attempts/20261205T160600274150Z/repo/src/tjtran.c"
    "/Volumes/UserFBWorkspace/questions/FS0E8292B9D6BBU68543R12064195DE100/attempts/20261205T160600274150Z/repo/doc/libjpeg.txt"
    "/Volumes/UserFBWorkspace/questions/FS0E8292B9D6BBU68543R12064195DE100/attempts/20261205T160600274150Z/repo/doc/structure.txt"
    "/Volumes/UserFBWorkspace/questions/FS0E8292B9D6BBU68543R12064195DE100/attempts/20261205T160600274150Z/repo/doc/usage.txt"
    "/Volumes/UserFBWorkspace/questions/FS0E8292B9D6BBU68543R12064195DE100/attempts/20261205T160600274150Z/repo/doc/wizard.txt"
    "/Volumes/UserFBWorkspace/questions/FS0E8292B9D6BBU68543R12064195DE100/attempts/20261205T160600274150Z/repo/LICENSE.md"
    )
endif()

if(CMAKE_INSTALL_COMPONENT STREQUAL "man" OR NOT CMAKE_INSTALL_COMPONENT)
  file(INSTALL DESTINATION "${CMAKE_INSTALL_PREFIX}/man/man1" TYPE FILE FILES
    "/Volumes/UserFBWorkspace/questions/FS0E8292B9D6BBU68543R12064195DE100/attempts/20261205T160600274150Z/repo/doc/cjpeg.1"
    "/Volumes/UserFBWorkspace/questions/FS0E8292B9D6BBU68543R12064195DE100/attempts/20261205T160600274150Z/repo/doc/djpeg.1"
    "/Volumes/UserFBWorkspace/questions/FS0E8292B9D6BBU68543R12064195DE100/attempts/20261205T160600274150Z/repo/doc/jpegtran.1"
    "/Volumes/UserFBWorkspace/questions/FS0E8292B9D6BBU68543R12064195DE100/attempts/20261205T160600274150Z/repo/doc/rdjpgcom.1"
    "/Volumes/UserFBWorkspace/questions/FS0E8292B9D6BBU68543R12064195DE100/attempts/20261205T160600274150Z/repo/doc/wrjpgcom.1"
    )
endif()

if(CMAKE_INSTALL_COMPONENT STREQUAL "lib" OR NOT CMAKE_INSTALL_COMPONENT)
  file(INSTALL DESTINATION "${CMAKE_INSTALL_PREFIX}/lib/pkgconfig" TYPE FILE FILES "/Volumes/UserFBWorkspace/questions/FS0E8292B9D6BBU68543R12064195DE100/attempts/20261205T160600274150Z/repo/.task-build/pkgscripts/libjpeg.pc")
endif()

if(CMAKE_INSTALL_COMPONENT STREQUAL "lib" OR NOT CMAKE_INSTALL_COMPONENT)
  file(INSTALL DESTINATION "${CMAKE_INSTALL_PREFIX}/lib/cmake/libjpeg-turbo" TYPE FILE FILES
    "/Volumes/UserFBWorkspace/questions/FS0E8292B9D6BBU68543R12064195DE100/attempts/20261205T160600274150Z/repo/.task-build/pkgscripts/libjpeg-turboConfig.cmake"
    "/Volumes/UserFBWorkspace/questions/FS0E8292B9D6BBU68543R12064195DE100/attempts/20261205T160600274150Z/repo/.task-build/pkgscripts/libjpeg-turboConfigVersion.cmake"
    )
endif()

if(CMAKE_INSTALL_COMPONENT STREQUAL "lib" OR NOT CMAKE_INSTALL_COMPONENT)
  if(EXISTS "$ENV{DESTDIR}${CMAKE_INSTALL_PREFIX}/lib/cmake/libjpeg-turbo/libjpeg-turboTargets.cmake")
    file(DIFFERENT _cmake_export_file_changed FILES
         "$ENV{DESTDIR}${CMAKE_INSTALL_PREFIX}/lib/cmake/libjpeg-turbo/libjpeg-turboTargets.cmake"
         "/Volumes/UserFBWorkspace/questions/FS0E8292B9D6BBU68543R12064195DE100/attempts/20261205T160600274150Z/repo/.task-build/CMakeFiles/Export/f0d506f335508d6549928070f26fb787/libjpeg-turboTargets.cmake")
    if(_cmake_export_file_changed)
      file(GLOB _cmake_old_config_files "$ENV{DESTDIR}${CMAKE_INSTALL_PREFIX}/lib/cmake/libjpeg-turbo/libjpeg-turboTargets-*.cmake")
      if(_cmake_old_config_files)
        string(REPLACE ";" ", " _cmake_old_config_files_text "${_cmake_old_config_files}")
        message(STATUS "Old export file \"$ENV{DESTDIR}${CMAKE_INSTALL_PREFIX}/lib/cmake/libjpeg-turbo/libjpeg-turboTargets.cmake\" will be replaced.  Removing files [${_cmake_old_config_files_text}].")
        unset(_cmake_old_config_files_text)
        file(REMOVE ${_cmake_old_config_files})
      endif()
      unset(_cmake_old_config_files)
    endif()
    unset(_cmake_export_file_changed)
  endif()
  file(INSTALL DESTINATION "${CMAKE_INSTALL_PREFIX}/lib/cmake/libjpeg-turbo" TYPE FILE FILES "/Volumes/UserFBWorkspace/questions/FS0E8292B9D6BBU68543R12064195DE100/attempts/20261205T160600274150Z/repo/.task-build/CMakeFiles/Export/f0d506f335508d6549928070f26fb787/libjpeg-turboTargets.cmake")
  if(CMAKE_INSTALL_CONFIG_NAME MATCHES "^([Rr][Ee][Ll][Ee][Aa][Ss][Ee])$")
    file(INSTALL DESTINATION "${CMAKE_INSTALL_PREFIX}/lib/cmake/libjpeg-turbo" TYPE FILE FILES "/Volumes/UserFBWorkspace/questions/FS0E8292B9D6BBU68543R12064195DE100/attempts/20261205T160600274150Z/repo/.task-build/CMakeFiles/Export/f0d506f335508d6549928070f26fb787/libjpeg-turboTargets-release.cmake")
  endif()
endif()

if(CMAKE_INSTALL_COMPONENT STREQUAL "include" OR NOT CMAKE_INSTALL_COMPONENT)
  file(INSTALL DESTINATION "${CMAKE_INSTALL_PREFIX}/include" TYPE FILE FILES
    "/Volumes/UserFBWorkspace/questions/FS0E8292B9D6BBU68543R12064195DE100/attempts/20261205T160600274150Z/repo/.task-build/jconfig.h"
    "/Volumes/UserFBWorkspace/questions/FS0E8292B9D6BBU68543R12064195DE100/attempts/20261205T160600274150Z/repo/src/jerror.h"
    "/Volumes/UserFBWorkspace/questions/FS0E8292B9D6BBU68543R12064195DE100/attempts/20261205T160600274150Z/repo/src/jmorecfg.h"
    "/Volumes/UserFBWorkspace/questions/FS0E8292B9D6BBU68543R12064195DE100/attempts/20261205T160600274150Z/repo/src/jpeglib.h"
    )
endif()

string(REPLACE ";" "\n" CMAKE_INSTALL_MANIFEST_CONTENT
       "${CMAKE_INSTALL_MANIFEST_FILES}")
if(CMAKE_INSTALL_LOCAL_ONLY)
  file(WRITE "/Volumes/UserFBWorkspace/questions/FS0E8292B9D6BBU68543R12064195DE100/attempts/20261205T160600274150Z/repo/.task-build/install_local_manifest.txt"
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
  file(WRITE "/Volumes/UserFBWorkspace/questions/FS0E8292B9D6BBU68543R12064195DE100/attempts/20261205T160600274150Z/repo/.task-build/${CMAKE_INSTALL_MANIFEST}"
     "${CMAKE_INSTALL_MANIFEST_CONTENT}")
endif()
