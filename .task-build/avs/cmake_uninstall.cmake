if(NOT EXISTS "/Volumes/UserFBWorkspace/questions/FS2513BF14F040U54370/attempts/20261130T161242350861Z/repo/.task-build/avs/install_manifest.txt")
  message(FATAL_ERROR "Cannot find install manifest: /Volumes/UserFBWorkspace/questions/FS2513BF14F040U54370/attempts/20261130T161242350861Z/repo/.task-build/avs/install_manifest.txt")
endif(NOT EXISTS "/Volumes/UserFBWorkspace/questions/FS2513BF14F040U54370/attempts/20261130T161242350861Z/repo/.task-build/avs/install_manifest.txt")

file(READ "/Volumes/UserFBWorkspace/questions/FS2513BF14F040U54370/attempts/20261130T161242350861Z/repo/.task-build/avs/install_manifest.txt" files)
string(REGEX REPLACE "\n" ";" files "${files}")
foreach(file ${files})
  message(STATUS "Uninstalling $ENV{DESTDIR}${file}")
  if(IS_SYMLINK "$ENV{DESTDIR}${file}" OR EXISTS "$ENV{DESTDIR}${file}")
    exec_program(
      "/opt/homebrew/bin/cmake" ARGS "-E remove \"$ENV{DESTDIR}${file}\""
      OUTPUT_VARIABLE rm_out
      RETURN_VALUE rm_retval
      )
    if(NOT "${rm_retval}" STREQUAL 0)
      message(FATAL_ERROR "Problem when removing $ENV{DESTDIR}${file}")
    endif(NOT "${rm_retval}" STREQUAL 0)
  else(IS_SYMLINK "$ENV{DESTDIR}${file}" OR EXISTS "$ENV{DESTDIR}${file}")
    message(STATUS "File $ENV{DESTDIR}${file} does not exist.")
  endif(IS_SYMLINK "$ENV{DESTDIR}${file}" OR EXISTS "$ENV{DESTDIR}${file}")
endforeach(file)
