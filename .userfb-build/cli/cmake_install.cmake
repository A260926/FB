# Install script for directory: /Volumes/UserFBWorkspace/questions/FS1BC2710D1BE0U45692/attempts/20261129T161955490008Z/repo/cli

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
    set(CMAKE_INSTALL_CONFIG_NAME "Debug")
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

if(CMAKE_INSTALL_COMPONENT STREQUAL "applications" OR NOT CMAKE_INSTALL_COMPONENT)
  list(APPEND CMAKE_ABSOLUTE_DESTINATION_FILES
   "/usr/local/bin/cppcheck")
  if(CMAKE_WARN_ON_ABSOLUTE_INSTALL_DESTINATION)
    message(WARNING "ABSOLUTE path INSTALL DESTINATION : ${CMAKE_ABSOLUTE_DESTINATION_FILES}")
  endif()
  if(CMAKE_ERROR_ON_ABSOLUTE_INSTALL_DESTINATION)
    message(FATAL_ERROR "ABSOLUTE path INSTALL DESTINATION forbidden (by caller): ${CMAKE_ABSOLUTE_DESTINATION_FILES}")
  endif()
  file(INSTALL DESTINATION "/usr/local/bin" TYPE EXECUTABLE FILES "/Volumes/UserFBWorkspace/questions/FS1BC2710D1BE0U45692/attempts/20261129T161955490008Z/repo/.userfb-build/bin/cppcheck")
  if(EXISTS "$ENV{DESTDIR}/usr/local/bin/cppcheck" AND
     NOT IS_SYMLINK "$ENV{DESTDIR}/usr/local/bin/cppcheck")
    if(CMAKE_INSTALL_DO_STRIP)
      execute_process(COMMAND "/usr/bin/strip" -u -r "$ENV{DESTDIR}/usr/local/bin/cppcheck")
    endif()
  endif()
endif()

if(CMAKE_INSTALL_COMPONENT STREQUAL "applications" OR NOT CMAKE_INSTALL_COMPONENT)
  list(APPEND CMAKE_ABSOLUTE_DESTINATION_FILES
   "/usr/local/bin/cppcheck-htmlreport")
  if(CMAKE_WARN_ON_ABSOLUTE_INSTALL_DESTINATION)
    message(WARNING "ABSOLUTE path INSTALL DESTINATION : ${CMAKE_ABSOLUTE_DESTINATION_FILES}")
  endif()
  if(CMAKE_ERROR_ON_ABSOLUTE_INSTALL_DESTINATION)
    message(FATAL_ERROR "ABSOLUTE path INSTALL DESTINATION forbidden (by caller): ${CMAKE_ABSOLUTE_DESTINATION_FILES}")
  endif()
  file(INSTALL DESTINATION "/usr/local/bin" TYPE PROGRAM FILES "/Volumes/UserFBWorkspace/questions/FS1BC2710D1BE0U45692/attempts/20261129T161955490008Z/repo/htmlreport/cppcheck-htmlreport")
endif()

if(CMAKE_INSTALL_COMPONENT STREQUAL "headers" OR NOT CMAKE_INSTALL_COMPONENT)
  list(APPEND CMAKE_ABSOLUTE_DESTINATION_FILES
   "/usr/local/share/Cppcheck/addons/__init__.py;/usr/local/share/Cppcheck/addons/cppcheck.py;/usr/local/share/Cppcheck/addons/cppcheckdata.py;/usr/local/share/Cppcheck/addons/findcasts.py;/usr/local/share/Cppcheck/addons/misc.py;/usr/local/share/Cppcheck/addons/misra.py;/usr/local/share/Cppcheck/addons/misra_9.py;/usr/local/share/Cppcheck/addons/naming.py;/usr/local/share/Cppcheck/addons/namingng.py;/usr/local/share/Cppcheck/addons/runaddon.py;/usr/local/share/Cppcheck/addons/threadsafety.py;/usr/local/share/Cppcheck/addons/y2038.py")
  if(CMAKE_WARN_ON_ABSOLUTE_INSTALL_DESTINATION)
    message(WARNING "ABSOLUTE path INSTALL DESTINATION : ${CMAKE_ABSOLUTE_DESTINATION_FILES}")
  endif()
  if(CMAKE_ERROR_ON_ABSOLUTE_INSTALL_DESTINATION)
    message(FATAL_ERROR "ABSOLUTE path INSTALL DESTINATION forbidden (by caller): ${CMAKE_ABSOLUTE_DESTINATION_FILES}")
  endif()
  file(INSTALL DESTINATION "/usr/local/share/Cppcheck/addons" TYPE FILE FILES
    "/Volumes/UserFBWorkspace/questions/FS1BC2710D1BE0U45692/attempts/20261129T161955490008Z/repo/addons/__init__.py"
    "/Volumes/UserFBWorkspace/questions/FS1BC2710D1BE0U45692/attempts/20261129T161955490008Z/repo/addons/cppcheck.py"
    "/Volumes/UserFBWorkspace/questions/FS1BC2710D1BE0U45692/attempts/20261129T161955490008Z/repo/addons/cppcheckdata.py"
    "/Volumes/UserFBWorkspace/questions/FS1BC2710D1BE0U45692/attempts/20261129T161955490008Z/repo/addons/findcasts.py"
    "/Volumes/UserFBWorkspace/questions/FS1BC2710D1BE0U45692/attempts/20261129T161955490008Z/repo/addons/misc.py"
    "/Volumes/UserFBWorkspace/questions/FS1BC2710D1BE0U45692/attempts/20261129T161955490008Z/repo/addons/misra.py"
    "/Volumes/UserFBWorkspace/questions/FS1BC2710D1BE0U45692/attempts/20261129T161955490008Z/repo/addons/misra_9.py"
    "/Volumes/UserFBWorkspace/questions/FS1BC2710D1BE0U45692/attempts/20261129T161955490008Z/repo/addons/naming.py"
    "/Volumes/UserFBWorkspace/questions/FS1BC2710D1BE0U45692/attempts/20261129T161955490008Z/repo/addons/namingng.py"
    "/Volumes/UserFBWorkspace/questions/FS1BC2710D1BE0U45692/attempts/20261129T161955490008Z/repo/addons/runaddon.py"
    "/Volumes/UserFBWorkspace/questions/FS1BC2710D1BE0U45692/attempts/20261129T161955490008Z/repo/addons/threadsafety.py"
    "/Volumes/UserFBWorkspace/questions/FS1BC2710D1BE0U45692/attempts/20261129T161955490008Z/repo/addons/y2038.py"
    )
endif()

if(CMAKE_INSTALL_COMPONENT STREQUAL "headers" OR NOT CMAKE_INSTALL_COMPONENT)
  list(APPEND CMAKE_ABSOLUTE_DESTINATION_FILES
   "/usr/local/share/Cppcheck/addons/ROS_naming.json;/usr/local/share/Cppcheck/addons/namingng.config.json;/usr/local/share/Cppcheck/addons/namingng.json")
  if(CMAKE_WARN_ON_ABSOLUTE_INSTALL_DESTINATION)
    message(WARNING "ABSOLUTE path INSTALL DESTINATION : ${CMAKE_ABSOLUTE_DESTINATION_FILES}")
  endif()
  if(CMAKE_ERROR_ON_ABSOLUTE_INSTALL_DESTINATION)
    message(FATAL_ERROR "ABSOLUTE path INSTALL DESTINATION forbidden (by caller): ${CMAKE_ABSOLUTE_DESTINATION_FILES}")
  endif()
  file(INSTALL DESTINATION "/usr/local/share/Cppcheck/addons" TYPE FILE FILES
    "/Volumes/UserFBWorkspace/questions/FS1BC2710D1BE0U45692/attempts/20261129T161955490008Z/repo/addons/ROS_naming.json"
    "/Volumes/UserFBWorkspace/questions/FS1BC2710D1BE0U45692/attempts/20261129T161955490008Z/repo/addons/namingng.config.json"
    "/Volumes/UserFBWorkspace/questions/FS1BC2710D1BE0U45692/attempts/20261129T161955490008Z/repo/addons/namingng.json"
    )
endif()

if(CMAKE_INSTALL_COMPONENT STREQUAL "headers" OR NOT CMAKE_INSTALL_COMPONENT)
  list(APPEND CMAKE_ABSOLUTE_DESTINATION_FILES
   "/usr/local/share/Cppcheck/cfg/avr.cfg;/usr/local/share/Cppcheck/cfg/bento4.cfg;/usr/local/share/Cppcheck/cfg/boost.cfg;/usr/local/share/Cppcheck/cfg/bsd.cfg;/usr/local/share/Cppcheck/cfg/cairo.cfg;/usr/local/share/Cppcheck/cfg/cppcheck-lib.cfg;/usr/local/share/Cppcheck/cfg/cppunit.cfg;/usr/local/share/Cppcheck/cfg/dpdk.cfg;/usr/local/share/Cppcheck/cfg/embedded_sql.cfg;/usr/local/share/Cppcheck/cfg/emscripten.cfg;/usr/local/share/Cppcheck/cfg/ginac.cfg;/usr/local/share/Cppcheck/cfg/gnu.cfg;/usr/local/share/Cppcheck/cfg/googletest.cfg;/usr/local/share/Cppcheck/cfg/gtk.cfg;/usr/local/share/Cppcheck/cfg/icu.cfg;/usr/local/share/Cppcheck/cfg/kde.cfg;/usr/local/share/Cppcheck/cfg/libcerror.cfg;/usr/local/share/Cppcheck/cfg/libcurl.cfg;/usr/local/share/Cppcheck/cfg/libsigc++.cfg;/usr/local/share/Cppcheck/cfg/lua.cfg;/usr/local/share/Cppcheck/cfg/mfc.cfg;/usr/local/share/Cppcheck/cfg/microsoft_atl.cfg;/usr/local/share/Cppcheck/cfg/microsoft_sal.cfg;/usr/local/share/Cppcheck/cfg/microsoft_unittest.cfg;/usr/local/share/Cppcheck/cfg/motif.cfg;/usr/local/share/Cppcheck/cfg/nspr.cfg;/usr/local/share/Cppcheck/cfg/ntl.cfg;/usr/local/share/Cppcheck/cfg/opencv2.cfg;/usr/local/share/Cppcheck/cfg/opengl.cfg;/usr/local/share/Cppcheck/cfg/openmp.cfg;/usr/local/share/Cppcheck/cfg/openssl.cfg;/usr/local/share/Cppcheck/cfg/pcre.cfg;/usr/local/share/Cppcheck/cfg/posix.cfg;/usr/local/share/Cppcheck/cfg/protobuf.cfg;/usr/local/share/Cppcheck/cfg/python.cfg;/usr/local/share/Cppcheck/cfg/qt.cfg;/usr/local/share/Cppcheck/cfg/ruby.cfg;/usr/local/share/Cppcheck/cfg/sdl.cfg;/usr/local/share/Cppcheck/cfg/selinux.cfg;/usr/local/share/Cppcheck/cfg/sfml.cfg;/usr/local/share/Cppcheck/cfg/sqlite3.cfg;/usr/local/share/Cppcheck/cfg/std.cfg;/usr/local/share/Cppcheck/cfg/tinyxml2.cfg;/usr/local/share/Cppcheck/cfg/vcl.cfg;/usr/local/share/Cppcheck/cfg/windows.cfg;/usr/local/share/Cppcheck/cfg/wxsqlite3.cfg;/usr/local/share/Cppcheck/cfg/wxsvg.cfg;/usr/local/share/Cppcheck/cfg/wxwidgets.cfg;/usr/local/share/Cppcheck/cfg/zephyr.cfg;/usr/local/share/Cppcheck/cfg/zlib.cfg")
  if(CMAKE_WARN_ON_ABSOLUTE_INSTALL_DESTINATION)
    message(WARNING "ABSOLUTE path INSTALL DESTINATION : ${CMAKE_ABSOLUTE_DESTINATION_FILES}")
  endif()
  if(CMAKE_ERROR_ON_ABSOLUTE_INSTALL_DESTINATION)
    message(FATAL_ERROR "ABSOLUTE path INSTALL DESTINATION forbidden (by caller): ${CMAKE_ABSOLUTE_DESTINATION_FILES}")
  endif()
  file(INSTALL DESTINATION "/usr/local/share/Cppcheck/cfg" TYPE FILE FILES
    "/Volumes/UserFBWorkspace/questions/FS1BC2710D1BE0U45692/attempts/20261129T161955490008Z/repo/cfg/avr.cfg"
    "/Volumes/UserFBWorkspace/questions/FS1BC2710D1BE0U45692/attempts/20261129T161955490008Z/repo/cfg/bento4.cfg"
    "/Volumes/UserFBWorkspace/questions/FS1BC2710D1BE0U45692/attempts/20261129T161955490008Z/repo/cfg/boost.cfg"
    "/Volumes/UserFBWorkspace/questions/FS1BC2710D1BE0U45692/attempts/20261129T161955490008Z/repo/cfg/bsd.cfg"
    "/Volumes/UserFBWorkspace/questions/FS1BC2710D1BE0U45692/attempts/20261129T161955490008Z/repo/cfg/cairo.cfg"
    "/Volumes/UserFBWorkspace/questions/FS1BC2710D1BE0U45692/attempts/20261129T161955490008Z/repo/cfg/cppcheck-lib.cfg"
    "/Volumes/UserFBWorkspace/questions/FS1BC2710D1BE0U45692/attempts/20261129T161955490008Z/repo/cfg/cppunit.cfg"
    "/Volumes/UserFBWorkspace/questions/FS1BC2710D1BE0U45692/attempts/20261129T161955490008Z/repo/cfg/dpdk.cfg"
    "/Volumes/UserFBWorkspace/questions/FS1BC2710D1BE0U45692/attempts/20261129T161955490008Z/repo/cfg/embedded_sql.cfg"
    "/Volumes/UserFBWorkspace/questions/FS1BC2710D1BE0U45692/attempts/20261129T161955490008Z/repo/cfg/emscripten.cfg"
    "/Volumes/UserFBWorkspace/questions/FS1BC2710D1BE0U45692/attempts/20261129T161955490008Z/repo/cfg/ginac.cfg"
    "/Volumes/UserFBWorkspace/questions/FS1BC2710D1BE0U45692/attempts/20261129T161955490008Z/repo/cfg/gnu.cfg"
    "/Volumes/UserFBWorkspace/questions/FS1BC2710D1BE0U45692/attempts/20261129T161955490008Z/repo/cfg/googletest.cfg"
    "/Volumes/UserFBWorkspace/questions/FS1BC2710D1BE0U45692/attempts/20261129T161955490008Z/repo/cfg/gtk.cfg"
    "/Volumes/UserFBWorkspace/questions/FS1BC2710D1BE0U45692/attempts/20261129T161955490008Z/repo/cfg/icu.cfg"
    "/Volumes/UserFBWorkspace/questions/FS1BC2710D1BE0U45692/attempts/20261129T161955490008Z/repo/cfg/kde.cfg"
    "/Volumes/UserFBWorkspace/questions/FS1BC2710D1BE0U45692/attempts/20261129T161955490008Z/repo/cfg/libcerror.cfg"
    "/Volumes/UserFBWorkspace/questions/FS1BC2710D1BE0U45692/attempts/20261129T161955490008Z/repo/cfg/libcurl.cfg"
    "/Volumes/UserFBWorkspace/questions/FS1BC2710D1BE0U45692/attempts/20261129T161955490008Z/repo/cfg/libsigc++.cfg"
    "/Volumes/UserFBWorkspace/questions/FS1BC2710D1BE0U45692/attempts/20261129T161955490008Z/repo/cfg/lua.cfg"
    "/Volumes/UserFBWorkspace/questions/FS1BC2710D1BE0U45692/attempts/20261129T161955490008Z/repo/cfg/mfc.cfg"
    "/Volumes/UserFBWorkspace/questions/FS1BC2710D1BE0U45692/attempts/20261129T161955490008Z/repo/cfg/microsoft_atl.cfg"
    "/Volumes/UserFBWorkspace/questions/FS1BC2710D1BE0U45692/attempts/20261129T161955490008Z/repo/cfg/microsoft_sal.cfg"
    "/Volumes/UserFBWorkspace/questions/FS1BC2710D1BE0U45692/attempts/20261129T161955490008Z/repo/cfg/microsoft_unittest.cfg"
    "/Volumes/UserFBWorkspace/questions/FS1BC2710D1BE0U45692/attempts/20261129T161955490008Z/repo/cfg/motif.cfg"
    "/Volumes/UserFBWorkspace/questions/FS1BC2710D1BE0U45692/attempts/20261129T161955490008Z/repo/cfg/nspr.cfg"
    "/Volumes/UserFBWorkspace/questions/FS1BC2710D1BE0U45692/attempts/20261129T161955490008Z/repo/cfg/ntl.cfg"
    "/Volumes/UserFBWorkspace/questions/FS1BC2710D1BE0U45692/attempts/20261129T161955490008Z/repo/cfg/opencv2.cfg"
    "/Volumes/UserFBWorkspace/questions/FS1BC2710D1BE0U45692/attempts/20261129T161955490008Z/repo/cfg/opengl.cfg"
    "/Volumes/UserFBWorkspace/questions/FS1BC2710D1BE0U45692/attempts/20261129T161955490008Z/repo/cfg/openmp.cfg"
    "/Volumes/UserFBWorkspace/questions/FS1BC2710D1BE0U45692/attempts/20261129T161955490008Z/repo/cfg/openssl.cfg"
    "/Volumes/UserFBWorkspace/questions/FS1BC2710D1BE0U45692/attempts/20261129T161955490008Z/repo/cfg/pcre.cfg"
    "/Volumes/UserFBWorkspace/questions/FS1BC2710D1BE0U45692/attempts/20261129T161955490008Z/repo/cfg/posix.cfg"
    "/Volumes/UserFBWorkspace/questions/FS1BC2710D1BE0U45692/attempts/20261129T161955490008Z/repo/cfg/protobuf.cfg"
    "/Volumes/UserFBWorkspace/questions/FS1BC2710D1BE0U45692/attempts/20261129T161955490008Z/repo/cfg/python.cfg"
    "/Volumes/UserFBWorkspace/questions/FS1BC2710D1BE0U45692/attempts/20261129T161955490008Z/repo/cfg/qt.cfg"
    "/Volumes/UserFBWorkspace/questions/FS1BC2710D1BE0U45692/attempts/20261129T161955490008Z/repo/cfg/ruby.cfg"
    "/Volumes/UserFBWorkspace/questions/FS1BC2710D1BE0U45692/attempts/20261129T161955490008Z/repo/cfg/sdl.cfg"
    "/Volumes/UserFBWorkspace/questions/FS1BC2710D1BE0U45692/attempts/20261129T161955490008Z/repo/cfg/selinux.cfg"
    "/Volumes/UserFBWorkspace/questions/FS1BC2710D1BE0U45692/attempts/20261129T161955490008Z/repo/cfg/sfml.cfg"
    "/Volumes/UserFBWorkspace/questions/FS1BC2710D1BE0U45692/attempts/20261129T161955490008Z/repo/cfg/sqlite3.cfg"
    "/Volumes/UserFBWorkspace/questions/FS1BC2710D1BE0U45692/attempts/20261129T161955490008Z/repo/cfg/std.cfg"
    "/Volumes/UserFBWorkspace/questions/FS1BC2710D1BE0U45692/attempts/20261129T161955490008Z/repo/cfg/tinyxml2.cfg"
    "/Volumes/UserFBWorkspace/questions/FS1BC2710D1BE0U45692/attempts/20261129T161955490008Z/repo/cfg/vcl.cfg"
    "/Volumes/UserFBWorkspace/questions/FS1BC2710D1BE0U45692/attempts/20261129T161955490008Z/repo/cfg/windows.cfg"
    "/Volumes/UserFBWorkspace/questions/FS1BC2710D1BE0U45692/attempts/20261129T161955490008Z/repo/cfg/wxsqlite3.cfg"
    "/Volumes/UserFBWorkspace/questions/FS1BC2710D1BE0U45692/attempts/20261129T161955490008Z/repo/cfg/wxsvg.cfg"
    "/Volumes/UserFBWorkspace/questions/FS1BC2710D1BE0U45692/attempts/20261129T161955490008Z/repo/cfg/wxwidgets.cfg"
    "/Volumes/UserFBWorkspace/questions/FS1BC2710D1BE0U45692/attempts/20261129T161955490008Z/repo/cfg/zephyr.cfg"
    "/Volumes/UserFBWorkspace/questions/FS1BC2710D1BE0U45692/attempts/20261129T161955490008Z/repo/cfg/zlib.cfg"
    )
endif()

if(CMAKE_INSTALL_COMPONENT STREQUAL "headers" OR NOT CMAKE_INSTALL_COMPONENT)
  list(APPEND CMAKE_ABSOLUTE_DESTINATION_FILES
   "/usr/local/share/Cppcheck/platforms/aix_ppc64.xml;/usr/local/share/Cppcheck/platforms/arm32-wchar_t2.xml;/usr/local/share/Cppcheck/platforms/arm32-wchar_t4.xml;/usr/local/share/Cppcheck/platforms/arm64-wchar_t2.xml;/usr/local/share/Cppcheck/platforms/arm64-wchar_t4.xml;/usr/local/share/Cppcheck/platforms/avr8.xml;/usr/local/share/Cppcheck/platforms/cray_sv1.xml;/usr/local/share/Cppcheck/platforms/elbrus-e1cp.xml;/usr/local/share/Cppcheck/platforms/mips32.xml;/usr/local/share/Cppcheck/platforms/msp430_eabi_large_datamodel.xml;/usr/local/share/Cppcheck/platforms/pic16.xml;/usr/local/share/Cppcheck/platforms/pic8-enhanced.xml;/usr/local/share/Cppcheck/platforms/pic8.xml;/usr/local/share/Cppcheck/platforms/unix32-unsigned.xml;/usr/local/share/Cppcheck/platforms/unix64-unsigned.xml")
  if(CMAKE_WARN_ON_ABSOLUTE_INSTALL_DESTINATION)
    message(WARNING "ABSOLUTE path INSTALL DESTINATION : ${CMAKE_ABSOLUTE_DESTINATION_FILES}")
  endif()
  if(CMAKE_ERROR_ON_ABSOLUTE_INSTALL_DESTINATION)
    message(FATAL_ERROR "ABSOLUTE path INSTALL DESTINATION forbidden (by caller): ${CMAKE_ABSOLUTE_DESTINATION_FILES}")
  endif()
  file(INSTALL DESTINATION "/usr/local/share/Cppcheck/platforms" TYPE FILE FILES
    "/Volumes/UserFBWorkspace/questions/FS1BC2710D1BE0U45692/attempts/20261129T161955490008Z/repo/platforms/aix_ppc64.xml"
    "/Volumes/UserFBWorkspace/questions/FS1BC2710D1BE0U45692/attempts/20261129T161955490008Z/repo/platforms/arm32-wchar_t2.xml"
    "/Volumes/UserFBWorkspace/questions/FS1BC2710D1BE0U45692/attempts/20261129T161955490008Z/repo/platforms/arm32-wchar_t4.xml"
    "/Volumes/UserFBWorkspace/questions/FS1BC2710D1BE0U45692/attempts/20261129T161955490008Z/repo/platforms/arm64-wchar_t2.xml"
    "/Volumes/UserFBWorkspace/questions/FS1BC2710D1BE0U45692/attempts/20261129T161955490008Z/repo/platforms/arm64-wchar_t4.xml"
    "/Volumes/UserFBWorkspace/questions/FS1BC2710D1BE0U45692/attempts/20261129T161955490008Z/repo/platforms/avr8.xml"
    "/Volumes/UserFBWorkspace/questions/FS1BC2710D1BE0U45692/attempts/20261129T161955490008Z/repo/platforms/cray_sv1.xml"
    "/Volumes/UserFBWorkspace/questions/FS1BC2710D1BE0U45692/attempts/20261129T161955490008Z/repo/platforms/elbrus-e1cp.xml"
    "/Volumes/UserFBWorkspace/questions/FS1BC2710D1BE0U45692/attempts/20261129T161955490008Z/repo/platforms/mips32.xml"
    "/Volumes/UserFBWorkspace/questions/FS1BC2710D1BE0U45692/attempts/20261129T161955490008Z/repo/platforms/msp430_eabi_large_datamodel.xml"
    "/Volumes/UserFBWorkspace/questions/FS1BC2710D1BE0U45692/attempts/20261129T161955490008Z/repo/platforms/pic16.xml"
    "/Volumes/UserFBWorkspace/questions/FS1BC2710D1BE0U45692/attempts/20261129T161955490008Z/repo/platforms/pic8-enhanced.xml"
    "/Volumes/UserFBWorkspace/questions/FS1BC2710D1BE0U45692/attempts/20261129T161955490008Z/repo/platforms/pic8.xml"
    "/Volumes/UserFBWorkspace/questions/FS1BC2710D1BE0U45692/attempts/20261129T161955490008Z/repo/platforms/unix32-unsigned.xml"
    "/Volumes/UserFBWorkspace/questions/FS1BC2710D1BE0U45692/attempts/20261129T161955490008Z/repo/platforms/unix64-unsigned.xml"
    )
endif()

string(REPLACE ";" "\n" CMAKE_INSTALL_MANIFEST_CONTENT
       "${CMAKE_INSTALL_MANIFEST_FILES}")
if(CMAKE_INSTALL_LOCAL_ONLY)
  file(WRITE "/Volumes/UserFBWorkspace/questions/FS1BC2710D1BE0U45692/attempts/20261129T161955490008Z/repo/.userfb-build/cli/install_local_manifest.txt"
     "${CMAKE_INSTALL_MANIFEST_CONTENT}")
endif()
