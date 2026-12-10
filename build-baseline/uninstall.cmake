IF(NOT EXISTS "/Volumes/UserFBWorkspace/questions/FS59DE9A883EA3U70536R1211BB5B42520/attempts/20261210T162912341059Z/repo/build-baseline/install_manifest.txt")
  MESSAGE(FATAL_ERROR "Cannot find install manifest: \"/Volumes/UserFBWorkspace/questions/FS59DE9A883EA3U70536R1211BB5B42520/attempts/20261210T162912341059Z/repo/build-baseline/install_manifest.txt\"")
ENDIF(NOT EXISTS "/Volumes/UserFBWorkspace/questions/FS59DE9A883EA3U70536R1211BB5B42520/attempts/20261210T162912341059Z/repo/build-baseline/install_manifest.txt")

FILE(READ "/Volumes/UserFBWorkspace/questions/FS59DE9A883EA3U70536R1211BB5B42520/attempts/20261210T162912341059Z/repo/build-baseline/install_manifest.txt" files)
STRING(REGEX REPLACE "\n" ";" files "${files}")
FOREACH(file ${files})
  MESSAGE(STATUS "Uninstalling \"$ENV{DESTDIR}${file}\"")
  IF(EXISTS "$ENV{DESTDIR}${file}")
    EXEC_PROGRAM(
      "/opt/homebrew/bin/cmake" ARGS "-E remove \"$ENV{DESTDIR}${file}\""
      OUTPUT_VARIABLE rm_out
      RETURN_VALUE rm_retval
      )
    IF(NOT "${rm_retval}" STREQUAL 0)
      MESSAGE(FATAL_ERROR "Problem when removing \"$ENV{DESTDIR}${file}\"")
    ENDIF(NOT "${rm_retval}" STREQUAL 0)
  ELSE(EXISTS "$ENV{DESTDIR}${file}")
    MESSAGE(STATUS "File \"$ENV{DESTDIR}${file}\" does not exist.")
  ENDIF(EXISTS "$ENV{DESTDIR}${file}")
ENDFOREACH(file)
