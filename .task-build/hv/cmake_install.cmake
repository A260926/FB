# Install script for directory: /Volumes/UserFBWorkspace/questions/FS82B366663797U70335/attempts/20261207T174555517345Z/repo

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
    set(CMAKE_INSTALL_CONFIG_NAME "")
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
  file(INSTALL DESTINATION "${CMAKE_INSTALL_PREFIX}/lib" TYPE STATIC_LIBRARY FILES "/Volumes/UserFBWorkspace/questions/FS82B366663797U70335/attempts/20261207T174555517345Z/repo/.task-build/hv/lib/libhv.a")
  if(EXISTS "$ENV{DESTDIR}${CMAKE_INSTALL_PREFIX}/lib/libhv.a" AND
     NOT IS_SYMLINK "$ENV{DESTDIR}${CMAKE_INSTALL_PREFIX}/lib/libhv.a")
    execute_process(COMMAND "/usr/bin/ranlib" "$ENV{DESTDIR}${CMAKE_INSTALL_PREFIX}/lib/libhv.a")
  endif()
endif()

if(CMAKE_INSTALL_COMPONENT STREQUAL "Unspecified" OR NOT CMAKE_INSTALL_COMPONENT)
  file(INSTALL DESTINATION "${CMAKE_INSTALL_PREFIX}/include/hv" TYPE FILE FILES
    "/Volumes/UserFBWorkspace/questions/FS82B366663797U70335/attempts/20261207T174555517345Z/repo/hv.h"
    "/Volumes/UserFBWorkspace/questions/FS82B366663797U70335/attempts/20261207T174555517345Z/repo/hconfig.h"
    "/Volumes/UserFBWorkspace/questions/FS82B366663797U70335/attempts/20261207T174555517345Z/repo/hexport.h"
    "/Volumes/UserFBWorkspace/questions/FS82B366663797U70335/attempts/20261207T174555517345Z/repo/base/hplatform.h"
    "/Volumes/UserFBWorkspace/questions/FS82B366663797U70335/attempts/20261207T174555517345Z/repo/base/hdef.h"
    "/Volumes/UserFBWorkspace/questions/FS82B366663797U70335/attempts/20261207T174555517345Z/repo/base/hatomic.h"
    "/Volumes/UserFBWorkspace/questions/FS82B366663797U70335/attempts/20261207T174555517345Z/repo/base/herr.h"
    "/Volumes/UserFBWorkspace/questions/FS82B366663797U70335/attempts/20261207T174555517345Z/repo/base/htime.h"
    "/Volumes/UserFBWorkspace/questions/FS82B366663797U70335/attempts/20261207T174555517345Z/repo/base/hmath.h"
    "/Volumes/UserFBWorkspace/questions/FS82B366663797U70335/attempts/20261207T174555517345Z/repo/base/hbase.h"
    "/Volumes/UserFBWorkspace/questions/FS82B366663797U70335/attempts/20261207T174555517345Z/repo/base/hversion.h"
    "/Volumes/UserFBWorkspace/questions/FS82B366663797U70335/attempts/20261207T174555517345Z/repo/base/hsysinfo.h"
    "/Volumes/UserFBWorkspace/questions/FS82B366663797U70335/attempts/20261207T174555517345Z/repo/base/hproc.h"
    "/Volumes/UserFBWorkspace/questions/FS82B366663797U70335/attempts/20261207T174555517345Z/repo/base/hthread.h"
    "/Volumes/UserFBWorkspace/questions/FS82B366663797U70335/attempts/20261207T174555517345Z/repo/base/hmutex.h"
    "/Volumes/UserFBWorkspace/questions/FS82B366663797U70335/attempts/20261207T174555517345Z/repo/base/hsocket.h"
    "/Volumes/UserFBWorkspace/questions/FS82B366663797U70335/attempts/20261207T174555517345Z/repo/base/hlog.h"
    "/Volumes/UserFBWorkspace/questions/FS82B366663797U70335/attempts/20261207T174555517345Z/repo/base/hbuf.h"
    "/Volumes/UserFBWorkspace/questions/FS82B366663797U70335/attempts/20261207T174555517345Z/repo/base/hmain.h"
    "/Volumes/UserFBWorkspace/questions/FS82B366663797U70335/attempts/20261207T174555517345Z/repo/base/hendian.h"
    "/Volumes/UserFBWorkspace/questions/FS82B366663797U70335/attempts/20261207T174555517345Z/repo/ssl/hssl.h"
    "/Volumes/UserFBWorkspace/questions/FS82B366663797U70335/attempts/20261207T174555517345Z/repo/event/hloop.h"
    "/Volumes/UserFBWorkspace/questions/FS82B366663797U70335/attempts/20261207T174555517345Z/repo/event/nlog.h"
    "/Volumes/UserFBWorkspace/questions/FS82B366663797U70335/attempts/20261207T174555517345Z/repo/event/hdns.h"
    "/Volumes/UserFBWorkspace/questions/FS82B366663797U70335/attempts/20261207T174555517345Z/repo/util/base64.h"
    "/Volumes/UserFBWorkspace/questions/FS82B366663797U70335/attempts/20261207T174555517345Z/repo/util/md5.h"
    "/Volumes/UserFBWorkspace/questions/FS82B366663797U70335/attempts/20261207T174555517345Z/repo/util/sha1.h"
    "/Volumes/UserFBWorkspace/questions/FS82B366663797U70335/attempts/20261207T174555517345Z/repo/cpputil/hmap.h"
    "/Volumes/UserFBWorkspace/questions/FS82B366663797U70335/attempts/20261207T174555517345Z/repo/cpputil/hstring.h"
    "/Volumes/UserFBWorkspace/questions/FS82B366663797U70335/attempts/20261207T174555517345Z/repo/cpputil/hfile.h"
    "/Volumes/UserFBWorkspace/questions/FS82B366663797U70335/attempts/20261207T174555517345Z/repo/cpputil/hpath.h"
    "/Volumes/UserFBWorkspace/questions/FS82B366663797U70335/attempts/20261207T174555517345Z/repo/cpputil/hdir.h"
    "/Volumes/UserFBWorkspace/questions/FS82B366663797U70335/attempts/20261207T174555517345Z/repo/cpputil/hurl.h"
    "/Volumes/UserFBWorkspace/questions/FS82B366663797U70335/attempts/20261207T174555517345Z/repo/cpputil/hscope.h"
    "/Volumes/UserFBWorkspace/questions/FS82B366663797U70335/attempts/20261207T174555517345Z/repo/cpputil/hthreadpool.h"
    "/Volumes/UserFBWorkspace/questions/FS82B366663797U70335/attempts/20261207T174555517345Z/repo/cpputil/hasync.h"
    "/Volumes/UserFBWorkspace/questions/FS82B366663797U70335/attempts/20261207T174555517345Z/repo/cpputil/hobjectpool.h"
    "/Volumes/UserFBWorkspace/questions/FS82B366663797U70335/attempts/20261207T174555517345Z/repo/cpputil/ifconfig.h"
    "/Volumes/UserFBWorkspace/questions/FS82B366663797U70335/attempts/20261207T174555517345Z/repo/cpputil/iniparser.h"
    "/Volumes/UserFBWorkspace/questions/FS82B366663797U70335/attempts/20261207T174555517345Z/repo/cpputil/json.hpp"
    "/Volumes/UserFBWorkspace/questions/FS82B366663797U70335/attempts/20261207T174555517345Z/repo/cpputil/singleton.h"
    "/Volumes/UserFBWorkspace/questions/FS82B366663797U70335/attempts/20261207T174555517345Z/repo/cpputil/LRUCache.h"
    "/Volumes/UserFBWorkspace/questions/FS82B366663797U70335/attempts/20261207T174555517345Z/repo/cpputil/ThreadLocalStorage.h"
    "/Volumes/UserFBWorkspace/questions/FS82B366663797U70335/attempts/20261207T174555517345Z/repo/evpp/Buffer.h"
    "/Volumes/UserFBWorkspace/questions/FS82B366663797U70335/attempts/20261207T174555517345Z/repo/evpp/Channel.h"
    "/Volumes/UserFBWorkspace/questions/FS82B366663797U70335/attempts/20261207T174555517345Z/repo/evpp/Event.h"
    "/Volumes/UserFBWorkspace/questions/FS82B366663797U70335/attempts/20261207T174555517345Z/repo/evpp/EventLoop.h"
    "/Volumes/UserFBWorkspace/questions/FS82B366663797U70335/attempts/20261207T174555517345Z/repo/evpp/EventLoopThread.h"
    "/Volumes/UserFBWorkspace/questions/FS82B366663797U70335/attempts/20261207T174555517345Z/repo/evpp/EventLoopThreadPool.h"
    "/Volumes/UserFBWorkspace/questions/FS82B366663797U70335/attempts/20261207T174555517345Z/repo/evpp/Status.h"
    "/Volumes/UserFBWorkspace/questions/FS82B366663797U70335/attempts/20261207T174555517345Z/repo/evpp/TcpClient.h"
    "/Volumes/UserFBWorkspace/questions/FS82B366663797U70335/attempts/20261207T174555517345Z/repo/evpp/TcpServer.h"
    "/Volumes/UserFBWorkspace/questions/FS82B366663797U70335/attempts/20261207T174555517345Z/repo/evpp/UdpClient.h"
    "/Volumes/UserFBWorkspace/questions/FS82B366663797U70335/attempts/20261207T174555517345Z/repo/evpp/UdpServer.h"
    "/Volumes/UserFBWorkspace/questions/FS82B366663797U70335/attempts/20261207T174555517345Z/repo/evpp/TLVMessage.h"
    "/Volumes/UserFBWorkspace/questions/FS82B366663797U70335/attempts/20261207T174555517345Z/repo/evpp/TLVChannel.h"
    "/Volumes/UserFBWorkspace/questions/FS82B366663797U70335/attempts/20261207T174555517345Z/repo/evpp/TLVClient.h"
    "/Volumes/UserFBWorkspace/questions/FS82B366663797U70335/attempts/20261207T174555517345Z/repo/evpp/TLVServer.h"
    "/Volumes/UserFBWorkspace/questions/FS82B366663797U70335/attempts/20261207T174555517345Z/repo/http/httpdef.h"
    "/Volumes/UserFBWorkspace/questions/FS82B366663797U70335/attempts/20261207T174555517345Z/repo/http/wsdef.h"
    "/Volumes/UserFBWorkspace/questions/FS82B366663797U70335/attempts/20261207T174555517345Z/repo/http/http_content.h"
    "/Volumes/UserFBWorkspace/questions/FS82B366663797U70335/attempts/20261207T174555517345Z/repo/http/HttpMessage.h"
    "/Volumes/UserFBWorkspace/questions/FS82B366663797U70335/attempts/20261207T174555517345Z/repo/http/HttpParser.h"
    "/Volumes/UserFBWorkspace/questions/FS82B366663797U70335/attempts/20261207T174555517345Z/repo/http/WebSocketParser.h"
    "/Volumes/UserFBWorkspace/questions/FS82B366663797U70335/attempts/20261207T174555517345Z/repo/http/WebSocketChannel.h"
    "/Volumes/UserFBWorkspace/questions/FS82B366663797U70335/attempts/20261207T174555517345Z/repo/http/server/HttpServer.h"
    "/Volumes/UserFBWorkspace/questions/FS82B366663797U70335/attempts/20261207T174555517345Z/repo/http/server/HttpService.h"
    "/Volumes/UserFBWorkspace/questions/FS82B366663797U70335/attempts/20261207T174555517345Z/repo/http/server/HttpContext.h"
    "/Volumes/UserFBWorkspace/questions/FS82B366663797U70335/attempts/20261207T174555517345Z/repo/http/server/HttpResponseWriter.h"
    "/Volumes/UserFBWorkspace/questions/FS82B366663797U70335/attempts/20261207T174555517345Z/repo/http/server/WebSocketServer.h"
    )
endif()

if(CMAKE_INSTALL_COMPONENT STREQUAL "Unspecified" OR NOT CMAKE_INSTALL_COMPONENT)
  file(INSTALL DESTINATION "${CMAKE_INSTALL_PREFIX}/lib/cmake/libhv" TYPE FILE FILES
    "/Volumes/UserFBWorkspace/questions/FS82B366663797U70335/attempts/20261207T174555517345Z/repo/.task-build/hv/libhvConfig.cmake"
    "/Volumes/UserFBWorkspace/questions/FS82B366663797U70335/attempts/20261207T174555517345Z/repo/.task-build/hv/libhvConfigVersion.cmake"
    )
endif()

if(CMAKE_INSTALL_COMPONENT STREQUAL "Unspecified" OR NOT CMAKE_INSTALL_COMPONENT)
  if(EXISTS "$ENV{DESTDIR}${CMAKE_INSTALL_PREFIX}/lib/cmake/libhv/libhvTargets.cmake")
    file(DIFFERENT _cmake_export_file_changed FILES
         "$ENV{DESTDIR}${CMAKE_INSTALL_PREFIX}/lib/cmake/libhv/libhvTargets.cmake"
         "/Volumes/UserFBWorkspace/questions/FS82B366663797U70335/attempts/20261207T174555517345Z/repo/.task-build/hv/CMakeFiles/Export/51ac961e5020fc2ba22ceaef8285f800/libhvTargets.cmake")
    if(_cmake_export_file_changed)
      file(GLOB _cmake_old_config_files "$ENV{DESTDIR}${CMAKE_INSTALL_PREFIX}/lib/cmake/libhv/libhvTargets-*.cmake")
      if(_cmake_old_config_files)
        string(REPLACE ";" ", " _cmake_old_config_files_text "${_cmake_old_config_files}")
        message(STATUS "Old export file \"$ENV{DESTDIR}${CMAKE_INSTALL_PREFIX}/lib/cmake/libhv/libhvTargets.cmake\" will be replaced.  Removing files [${_cmake_old_config_files_text}].")
        unset(_cmake_old_config_files_text)
        file(REMOVE ${_cmake_old_config_files})
      endif()
      unset(_cmake_old_config_files)
    endif()
    unset(_cmake_export_file_changed)
  endif()
  file(INSTALL DESTINATION "${CMAKE_INSTALL_PREFIX}/lib/cmake/libhv" TYPE FILE FILES "/Volumes/UserFBWorkspace/questions/FS82B366663797U70335/attempts/20261207T174555517345Z/repo/.task-build/hv/CMakeFiles/Export/51ac961e5020fc2ba22ceaef8285f800/libhvTargets.cmake")
  if(CMAKE_INSTALL_CONFIG_NAME MATCHES "^()$")
    file(INSTALL DESTINATION "${CMAKE_INSTALL_PREFIX}/lib/cmake/libhv" TYPE FILE FILES "/Volumes/UserFBWorkspace/questions/FS82B366663797U70335/attempts/20261207T174555517345Z/repo/.task-build/hv/CMakeFiles/Export/51ac961e5020fc2ba22ceaef8285f800/libhvTargets-noconfig.cmake")
  endif()
endif()

string(REPLACE ";" "\n" CMAKE_INSTALL_MANIFEST_CONTENT
       "${CMAKE_INSTALL_MANIFEST_FILES}")
if(CMAKE_INSTALL_LOCAL_ONLY)
  file(WRITE "/Volumes/UserFBWorkspace/questions/FS82B366663797U70335/attempts/20261207T174555517345Z/repo/.task-build/hv/install_local_manifest.txt"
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
  file(WRITE "/Volumes/UserFBWorkspace/questions/FS82B366663797U70335/attempts/20261207T174555517345Z/repo/.task-build/hv/${CMAKE_INSTALL_MANIFEST}"
     "${CMAKE_INSTALL_MANIFEST_CONTENT}")
endif()
