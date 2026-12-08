# Install script for directory: /Volumes/UserFBWorkspace/questions/FS7C4BB02B289CU70626/attempts/20261208T173045142219Z/repo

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

if(CMAKE_INSTALL_COMPONENT STREQUAL "development" OR NOT CMAKE_INSTALL_COMPONENT)
  file(INSTALL DESTINATION "${CMAKE_INSTALL_PREFIX}/include/libxml2/libxml" TYPE FILE FILES
    "/Volumes/UserFBWorkspace/questions/FS7C4BB02B289CU70626/attempts/20261208T173045142219Z/repo/include/libxml/c14n.h"
    "/Volumes/UserFBWorkspace/questions/FS7C4BB02B289CU70626/attempts/20261208T173045142219Z/repo/include/libxml/catalog.h"
    "/Volumes/UserFBWorkspace/questions/FS7C4BB02B289CU70626/attempts/20261208T173045142219Z/repo/include/libxml/chvalid.h"
    "/Volumes/UserFBWorkspace/questions/FS7C4BB02B289CU70626/attempts/20261208T173045142219Z/repo/include/libxml/debugXML.h"
    "/Volumes/UserFBWorkspace/questions/FS7C4BB02B289CU70626/attempts/20261208T173045142219Z/repo/include/libxml/dict.h"
    "/Volumes/UserFBWorkspace/questions/FS7C4BB02B289CU70626/attempts/20261208T173045142219Z/repo/include/libxml/encoding.h"
    "/Volumes/UserFBWorkspace/questions/FS7C4BB02B289CU70626/attempts/20261208T173045142219Z/repo/include/libxml/entities.h"
    "/Volumes/UserFBWorkspace/questions/FS7C4BB02B289CU70626/attempts/20261208T173045142219Z/repo/include/libxml/globals.h"
    "/Volumes/UserFBWorkspace/questions/FS7C4BB02B289CU70626/attempts/20261208T173045142219Z/repo/include/libxml/hash.h"
    "/Volumes/UserFBWorkspace/questions/FS7C4BB02B289CU70626/attempts/20261208T173045142219Z/repo/include/libxml/HTMLparser.h"
    "/Volumes/UserFBWorkspace/questions/FS7C4BB02B289CU70626/attempts/20261208T173045142219Z/repo/include/libxml/HTMLtree.h"
    "/Volumes/UserFBWorkspace/questions/FS7C4BB02B289CU70626/attempts/20261208T173045142219Z/repo/include/libxml/list.h"
    "/Volumes/UserFBWorkspace/questions/FS7C4BB02B289CU70626/attempts/20261208T173045142219Z/repo/include/libxml/nanoftp.h"
    "/Volumes/UserFBWorkspace/questions/FS7C4BB02B289CU70626/attempts/20261208T173045142219Z/repo/include/libxml/nanohttp.h"
    "/Volumes/UserFBWorkspace/questions/FS7C4BB02B289CU70626/attempts/20261208T173045142219Z/repo/include/libxml/parser.h"
    "/Volumes/UserFBWorkspace/questions/FS7C4BB02B289CU70626/attempts/20261208T173045142219Z/repo/include/libxml/parserInternals.h"
    "/Volumes/UserFBWorkspace/questions/FS7C4BB02B289CU70626/attempts/20261208T173045142219Z/repo/include/libxml/pattern.h"
    "/Volumes/UserFBWorkspace/questions/FS7C4BB02B289CU70626/attempts/20261208T173045142219Z/repo/include/libxml/relaxng.h"
    "/Volumes/UserFBWorkspace/questions/FS7C4BB02B289CU70626/attempts/20261208T173045142219Z/repo/include/libxml/SAX.h"
    "/Volumes/UserFBWorkspace/questions/FS7C4BB02B289CU70626/attempts/20261208T173045142219Z/repo/include/libxml/SAX2.h"
    "/Volumes/UserFBWorkspace/questions/FS7C4BB02B289CU70626/attempts/20261208T173045142219Z/repo/include/libxml/schemasInternals.h"
    "/Volumes/UserFBWorkspace/questions/FS7C4BB02B289CU70626/attempts/20261208T173045142219Z/repo/include/libxml/schematron.h"
    "/Volumes/UserFBWorkspace/questions/FS7C4BB02B289CU70626/attempts/20261208T173045142219Z/repo/include/libxml/threads.h"
    "/Volumes/UserFBWorkspace/questions/FS7C4BB02B289CU70626/attempts/20261208T173045142219Z/repo/include/libxml/tree.h"
    "/Volumes/UserFBWorkspace/questions/FS7C4BB02B289CU70626/attempts/20261208T173045142219Z/repo/include/libxml/uri.h"
    "/Volumes/UserFBWorkspace/questions/FS7C4BB02B289CU70626/attempts/20261208T173045142219Z/repo/include/libxml/valid.h"
    "/Volumes/UserFBWorkspace/questions/FS7C4BB02B289CU70626/attempts/20261208T173045142219Z/repo/include/libxml/xinclude.h"
    "/Volumes/UserFBWorkspace/questions/FS7C4BB02B289CU70626/attempts/20261208T173045142219Z/repo/include/libxml/xlink.h"
    "/Volumes/UserFBWorkspace/questions/FS7C4BB02B289CU70626/attempts/20261208T173045142219Z/repo/include/libxml/xmlIO.h"
    "/Volumes/UserFBWorkspace/questions/FS7C4BB02B289CU70626/attempts/20261208T173045142219Z/repo/include/libxml/xmlautomata.h"
    "/Volumes/UserFBWorkspace/questions/FS7C4BB02B289CU70626/attempts/20261208T173045142219Z/repo/include/libxml/xmlerror.h"
    "/Volumes/UserFBWorkspace/questions/FS7C4BB02B289CU70626/attempts/20261208T173045142219Z/repo/include/libxml/xmlexports.h"
    "/Volumes/UserFBWorkspace/questions/FS7C4BB02B289CU70626/attempts/20261208T173045142219Z/repo/include/libxml/xmlmemory.h"
    "/Volumes/UserFBWorkspace/questions/FS7C4BB02B289CU70626/attempts/20261208T173045142219Z/repo/include/libxml/xmlmodule.h"
    "/Volumes/UserFBWorkspace/questions/FS7C4BB02B289CU70626/attempts/20261208T173045142219Z/repo/include/libxml/xmlreader.h"
    "/Volumes/UserFBWorkspace/questions/FS7C4BB02B289CU70626/attempts/20261208T173045142219Z/repo/include/libxml/xmlregexp.h"
    "/Volumes/UserFBWorkspace/questions/FS7C4BB02B289CU70626/attempts/20261208T173045142219Z/repo/include/libxml/xmlsave.h"
    "/Volumes/UserFBWorkspace/questions/FS7C4BB02B289CU70626/attempts/20261208T173045142219Z/repo/include/libxml/xmlschemas.h"
    "/Volumes/UserFBWorkspace/questions/FS7C4BB02B289CU70626/attempts/20261208T173045142219Z/repo/include/libxml/xmlschemastypes.h"
    "/Volumes/UserFBWorkspace/questions/FS7C4BB02B289CU70626/attempts/20261208T173045142219Z/repo/include/libxml/xmlstring.h"
    "/Volumes/UserFBWorkspace/questions/FS7C4BB02B289CU70626/attempts/20261208T173045142219Z/repo/include/libxml/xmlunicode.h"
    "/Volumes/UserFBWorkspace/questions/FS7C4BB02B289CU70626/attempts/20261208T173045142219Z/repo/include/libxml/xmlwriter.h"
    "/Volumes/UserFBWorkspace/questions/FS7C4BB02B289CU70626/attempts/20261208T173045142219Z/repo/include/libxml/xpath.h"
    "/Volumes/UserFBWorkspace/questions/FS7C4BB02B289CU70626/attempts/20261208T173045142219Z/repo/include/libxml/xpathInternals.h"
    "/Volumes/UserFBWorkspace/questions/FS7C4BB02B289CU70626/attempts/20261208T173045142219Z/repo/include/libxml/xpointer.h"
    )
endif()

if(CMAKE_INSTALL_COMPONENT STREQUAL "development" OR NOT CMAKE_INSTALL_COMPONENT)
  file(INSTALL DESTINATION "${CMAKE_INSTALL_PREFIX}/lib" TYPE STATIC_LIBRARY FILES "/Volumes/UserFBWorkspace/questions/FS7C4BB02B289CU70626/attempts/20261208T173045142219Z/repo/build/libxml2.a")
  if(EXISTS "$ENV{DESTDIR}${CMAKE_INSTALL_PREFIX}/lib/libxml2.a" AND
     NOT IS_SYMLINK "$ENV{DESTDIR}${CMAKE_INSTALL_PREFIX}/lib/libxml2.a")
    execute_process(COMMAND "/usr/bin/ranlib" "$ENV{DESTDIR}${CMAKE_INSTALL_PREFIX}/lib/libxml2.a")
  endif()
endif()

if(CMAKE_INSTALL_COMPONENT STREQUAL "documentation" OR NOT CMAKE_INSTALL_COMPONENT)
  file(INSTALL DESTINATION "${CMAKE_INSTALL_PREFIX}/share/man/man1" TYPE FILE FILES "/Volumes/UserFBWorkspace/questions/FS7C4BB02B289CU70626/attempts/20261208T173045142219Z/repo/doc/xml2-config.1")
endif()

if(CMAKE_INSTALL_COMPONENT STREQUAL "documentation" OR NOT CMAKE_INSTALL_COMPONENT)
  file(INSTALL DESTINATION "${CMAKE_INSTALL_PREFIX}/share/doc/libxml2" TYPE DIRECTORY FILES "/Volumes/UserFBWorkspace/questions/FS7C4BB02B289CU70626/attempts/20261208T173045142219Z/repo/doc/" REGEX "/makefile\\.[^/]*$" EXCLUDE REGEX "/meson\\.build$" EXCLUDE REGEX "/[^/]*\\.1$" EXCLUDE REGEX "/[^/]*\\.py$" EXCLUDE REGEX "/[^/]*\\.res$" EXCLUDE REGEX "/[^/]*\\.xml$" EXCLUDE REGEX "/[^/]*\\.xsl$" EXCLUDE)
endif()

if(CMAKE_INSTALL_COMPONENT STREQUAL "development" OR NOT CMAKE_INSTALL_COMPONENT)
  file(INSTALL DESTINATION "${CMAKE_INSTALL_PREFIX}/lib/cmake/libxml2-2.14.6" TYPE FILE FILES "/Volumes/UserFBWorkspace/questions/FS7C4BB02B289CU70626/attempts/20261208T173045142219Z/repo/build/libxml2-config.cmake")
endif()

if(CMAKE_INSTALL_COMPONENT STREQUAL "development" OR NOT CMAKE_INSTALL_COMPONENT)
  file(INSTALL DESTINATION "${CMAKE_INSTALL_PREFIX}/lib/cmake/libxml2-2.14.6" TYPE FILE FILES "/Volumes/UserFBWorkspace/questions/FS7C4BB02B289CU70626/attempts/20261208T173045142219Z/repo/build/libxml2-config-version.cmake")
endif()

if(CMAKE_INSTALL_COMPONENT STREQUAL "development" OR NOT CMAKE_INSTALL_COMPONENT)
  if(EXISTS "$ENV{DESTDIR}${CMAKE_INSTALL_PREFIX}/lib/cmake/libxml2-2.14.6/libxml2-export.cmake")
    file(DIFFERENT _cmake_export_file_changed FILES
         "$ENV{DESTDIR}${CMAKE_INSTALL_PREFIX}/lib/cmake/libxml2-2.14.6/libxml2-export.cmake"
         "/Volumes/UserFBWorkspace/questions/FS7C4BB02B289CU70626/attempts/20261208T173045142219Z/repo/build/CMakeFiles/Export/539901e852deb4d71a2987f4ed9b7b22/libxml2-export.cmake")
    if(_cmake_export_file_changed)
      file(GLOB _cmake_old_config_files "$ENV{DESTDIR}${CMAKE_INSTALL_PREFIX}/lib/cmake/libxml2-2.14.6/libxml2-export-*.cmake")
      if(_cmake_old_config_files)
        string(REPLACE ";" ", " _cmake_old_config_files_text "${_cmake_old_config_files}")
        message(STATUS "Old export file \"$ENV{DESTDIR}${CMAKE_INSTALL_PREFIX}/lib/cmake/libxml2-2.14.6/libxml2-export.cmake\" will be replaced.  Removing files [${_cmake_old_config_files_text}].")
        unset(_cmake_old_config_files_text)
        file(REMOVE ${_cmake_old_config_files})
      endif()
      unset(_cmake_old_config_files)
    endif()
    unset(_cmake_export_file_changed)
  endif()
  file(INSTALL DESTINATION "${CMAKE_INSTALL_PREFIX}/lib/cmake/libxml2-2.14.6" TYPE FILE FILES "/Volumes/UserFBWorkspace/questions/FS7C4BB02B289CU70626/attempts/20261208T173045142219Z/repo/build/CMakeFiles/Export/539901e852deb4d71a2987f4ed9b7b22/libxml2-export.cmake")
  if(CMAKE_INSTALL_CONFIG_NAME MATCHES "^([Rr][Ee][Ll][Ee][Aa][Ss][Ee])$")
    file(INSTALL DESTINATION "${CMAKE_INSTALL_PREFIX}/lib/cmake/libxml2-2.14.6" TYPE FILE FILES "/Volumes/UserFBWorkspace/questions/FS7C4BB02B289CU70626/attempts/20261208T173045142219Z/repo/build/CMakeFiles/Export/539901e852deb4d71a2987f4ed9b7b22/libxml2-export-release.cmake")
  endif()
endif()

if(CMAKE_INSTALL_COMPONENT STREQUAL "development" OR NOT CMAKE_INSTALL_COMPONENT)
  file(INSTALL DESTINATION "${CMAKE_INSTALL_PREFIX}/include/libxml2/libxml" TYPE FILE FILES "/Volumes/UserFBWorkspace/questions/FS7C4BB02B289CU70626/attempts/20261208T173045142219Z/repo/build/libxml/xmlversion.h")
endif()

if(CMAKE_INSTALL_COMPONENT STREQUAL "development" OR NOT CMAKE_INSTALL_COMPONENT)
  file(INSTALL DESTINATION "${CMAKE_INSTALL_PREFIX}/lib/pkgconfig" TYPE FILE FILES "/Volumes/UserFBWorkspace/questions/FS7C4BB02B289CU70626/attempts/20261208T173045142219Z/repo/build/libxml-2.0.pc")
endif()

if(CMAKE_INSTALL_COMPONENT STREQUAL "development" OR NOT CMAKE_INSTALL_COMPONENT)
  file(INSTALL DESTINATION "${CMAKE_INSTALL_PREFIX}/bin" TYPE PROGRAM FILES "/Volumes/UserFBWorkspace/questions/FS7C4BB02B289CU70626/attempts/20261208T173045142219Z/repo/build/xml2-config")
endif()

string(REPLACE ";" "\n" CMAKE_INSTALL_MANIFEST_CONTENT
       "${CMAKE_INSTALL_MANIFEST_FILES}")
if(CMAKE_INSTALL_LOCAL_ONLY)
  file(WRITE "/Volumes/UserFBWorkspace/questions/FS7C4BB02B289CU70626/attempts/20261208T173045142219Z/repo/build/install_local_manifest.txt"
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
  file(WRITE "/Volumes/UserFBWorkspace/questions/FS7C4BB02B289CU70626/attempts/20261208T173045142219Z/repo/build/${CMAKE_INSTALL_MANIFEST}"
     "${CMAKE_INSTALL_MANIFEST_CONTENT}")
endif()
