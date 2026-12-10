# Install script for directory: /Volumes/UserFBWorkspace/questions/FS59DE9A883EA3U70536R1211BB5B42520/attempts/20261210T162912341059Z/repo/lib/unittestpp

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
  file(INSTALL DESTINATION "${CMAKE_INSTALL_PREFIX}/lib" TYPE STATIC_LIBRARY FILES "/Volumes/UserFBWorkspace/questions/FS59DE9A883EA3U70536R1211BB5B42520/attempts/20261210T162912341059Z/repo/build-baseline/lib/unittestpp/libUnitTest++.a")
  if(EXISTS "$ENV{DESTDIR}${CMAKE_INSTALL_PREFIX}/lib/libUnitTest++.a" AND
     NOT IS_SYMLINK "$ENV{DESTDIR}${CMAKE_INSTALL_PREFIX}/lib/libUnitTest++.a")
    execute_process(COMMAND "/usr/bin/ranlib" "$ENV{DESTDIR}${CMAKE_INSTALL_PREFIX}/lib/libUnitTest++.a")
  endif()
endif()

if(CMAKE_INSTALL_COMPONENT STREQUAL "Unspecified" OR NOT CMAKE_INSTALL_COMPONENT)
  include("/Volumes/UserFBWorkspace/questions/FS59DE9A883EA3U70536R1211BB5B42520/attempts/20261210T162912341059Z/repo/build-baseline/lib/unittestpp/CMakeFiles/UnitTest++.dir/install-cxx-module-bmi-Release.cmake" OPTIONAL)
endif()

if(CMAKE_INSTALL_COMPONENT STREQUAL "Unspecified" OR NOT CMAKE_INSTALL_COMPONENT)
  file(INSTALL DESTINATION "${CMAKE_INSTALL_PREFIX}/include/UnitTest++" TYPE FILE FILES
    "/Volumes/UserFBWorkspace/questions/FS59DE9A883EA3U70536R1211BB5B42520/attempts/20261210T162912341059Z/repo/lib/unittestpp/UnitTest++/AssertException.h"
    "/Volumes/UserFBWorkspace/questions/FS59DE9A883EA3U70536R1211BB5B42520/attempts/20261210T162912341059Z/repo/lib/unittestpp/UnitTest++/CheckMacros.h"
    "/Volumes/UserFBWorkspace/questions/FS59DE9A883EA3U70536R1211BB5B42520/attempts/20261210T162912341059Z/repo/lib/unittestpp/UnitTest++/Checks.h"
    "/Volumes/UserFBWorkspace/questions/FS59DE9A883EA3U70536R1211BB5B42520/attempts/20261210T162912341059Z/repo/lib/unittestpp/UnitTest++/CompositeTestReporter.h"
    "/Volumes/UserFBWorkspace/questions/FS59DE9A883EA3U70536R1211BB5B42520/attempts/20261210T162912341059Z/repo/lib/unittestpp/UnitTest++/Config.h"
    "/Volumes/UserFBWorkspace/questions/FS59DE9A883EA3U70536R1211BB5B42520/attempts/20261210T162912341059Z/repo/lib/unittestpp/UnitTest++/CurrentTest.h"
    "/Volumes/UserFBWorkspace/questions/FS59DE9A883EA3U70536R1211BB5B42520/attempts/20261210T162912341059Z/repo/lib/unittestpp/UnitTest++/DeferredTestReporter.h"
    "/Volumes/UserFBWorkspace/questions/FS59DE9A883EA3U70536R1211BB5B42520/attempts/20261210T162912341059Z/repo/lib/unittestpp/UnitTest++/DeferredTestResult.h"
    "/Volumes/UserFBWorkspace/questions/FS59DE9A883EA3U70536R1211BB5B42520/attempts/20261210T162912341059Z/repo/lib/unittestpp/UnitTest++/ExceptionMacros.h"
    "/Volumes/UserFBWorkspace/questions/FS59DE9A883EA3U70536R1211BB5B42520/attempts/20261210T162912341059Z/repo/lib/unittestpp/UnitTest++/ExecuteTest.h"
    "/Volumes/UserFBWorkspace/questions/FS59DE9A883EA3U70536R1211BB5B42520/attempts/20261210T162912341059Z/repo/lib/unittestpp/UnitTest++/HelperMacros.h"
    "/Volumes/UserFBWorkspace/questions/FS59DE9A883EA3U70536R1211BB5B42520/attempts/20261210T162912341059Z/repo/lib/unittestpp/UnitTest++/MemoryOutStream.h"
    "/Volumes/UserFBWorkspace/questions/FS59DE9A883EA3U70536R1211BB5B42520/attempts/20261210T162912341059Z/repo/lib/unittestpp/UnitTest++/ReportAssert.h"
    "/Volumes/UserFBWorkspace/questions/FS59DE9A883EA3U70536R1211BB5B42520/attempts/20261210T162912341059Z/repo/lib/unittestpp/UnitTest++/ReportAssertImpl.h"
    "/Volumes/UserFBWorkspace/questions/FS59DE9A883EA3U70536R1211BB5B42520/attempts/20261210T162912341059Z/repo/lib/unittestpp/UnitTest++/Test.h"
    "/Volumes/UserFBWorkspace/questions/FS59DE9A883EA3U70536R1211BB5B42520/attempts/20261210T162912341059Z/repo/lib/unittestpp/UnitTest++/TestDetails.h"
    "/Volumes/UserFBWorkspace/questions/FS59DE9A883EA3U70536R1211BB5B42520/attempts/20261210T162912341059Z/repo/lib/unittestpp/UnitTest++/TestList.h"
    "/Volumes/UserFBWorkspace/questions/FS59DE9A883EA3U70536R1211BB5B42520/attempts/20261210T162912341059Z/repo/lib/unittestpp/UnitTest++/TestMacros.h"
    "/Volumes/UserFBWorkspace/questions/FS59DE9A883EA3U70536R1211BB5B42520/attempts/20261210T162912341059Z/repo/lib/unittestpp/UnitTest++/TestReporter.h"
    "/Volumes/UserFBWorkspace/questions/FS59DE9A883EA3U70536R1211BB5B42520/attempts/20261210T162912341059Z/repo/lib/unittestpp/UnitTest++/TestReporterStdout.h"
    "/Volumes/UserFBWorkspace/questions/FS59DE9A883EA3U70536R1211BB5B42520/attempts/20261210T162912341059Z/repo/lib/unittestpp/UnitTest++/TestResults.h"
    "/Volumes/UserFBWorkspace/questions/FS59DE9A883EA3U70536R1211BB5B42520/attempts/20261210T162912341059Z/repo/lib/unittestpp/UnitTest++/TestRunner.h"
    "/Volumes/UserFBWorkspace/questions/FS59DE9A883EA3U70536R1211BB5B42520/attempts/20261210T162912341059Z/repo/lib/unittestpp/UnitTest++/TestSuite.h"
    "/Volumes/UserFBWorkspace/questions/FS59DE9A883EA3U70536R1211BB5B42520/attempts/20261210T162912341059Z/repo/lib/unittestpp/UnitTest++/TimeConstraint.h"
    "/Volumes/UserFBWorkspace/questions/FS59DE9A883EA3U70536R1211BB5B42520/attempts/20261210T162912341059Z/repo/lib/unittestpp/UnitTest++/TimeHelpers.h"
    "/Volumes/UserFBWorkspace/questions/FS59DE9A883EA3U70536R1211BB5B42520/attempts/20261210T162912341059Z/repo/lib/unittestpp/UnitTest++/UnitTest++.h"
    "/Volumes/UserFBWorkspace/questions/FS59DE9A883EA3U70536R1211BB5B42520/attempts/20261210T162912341059Z/repo/lib/unittestpp/UnitTest++/UnitTestPP.h"
    "/Volumes/UserFBWorkspace/questions/FS59DE9A883EA3U70536R1211BB5B42520/attempts/20261210T162912341059Z/repo/lib/unittestpp/UnitTest++/XmlTestReporter.h"
    )
endif()

if(CMAKE_INSTALL_COMPONENT STREQUAL "Unspecified" OR NOT CMAKE_INSTALL_COMPONENT)
  file(INSTALL DESTINATION "${CMAKE_INSTALL_PREFIX}/include/UnitTest++/Posix" TYPE FILE FILES
    "/Volumes/UserFBWorkspace/questions/FS59DE9A883EA3U70536R1211BB5B42520/attempts/20261210T162912341059Z/repo/lib/unittestpp/UnitTest++/Posix/SignalTranslator.h"
    "/Volumes/UserFBWorkspace/questions/FS59DE9A883EA3U70536R1211BB5B42520/attempts/20261210T162912341059Z/repo/lib/unittestpp/UnitTest++/Posix/TimeHelpers.h"
    )
endif()

string(REPLACE ";" "\n" CMAKE_INSTALL_MANIFEST_CONTENT
       "${CMAKE_INSTALL_MANIFEST_FILES}")
if(CMAKE_INSTALL_LOCAL_ONLY)
  file(WRITE "/Volumes/UserFBWorkspace/questions/FS59DE9A883EA3U70536R1211BB5B42520/attempts/20261210T162912341059Z/repo/build-baseline/lib/unittestpp/install_local_manifest.txt"
     "${CMAKE_INSTALL_MANIFEST_CONTENT}")
endif()
