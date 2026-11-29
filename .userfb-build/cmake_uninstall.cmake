# -----------------------------------------------
# File that provides "make uninstall" target
#  We use the file 'install_manifest.txt'
# -----------------------------------------------
if(NOT EXISTS "/Volumes/UserFBWorkspace/questions/FS1BC2710D1BE0U45692/attempts/20261129T161955490008Z/repo/.userfb-build/install_manifest.txt")
  message(FATAL_ERROR "Cannot find install manifest: \"/Volumes/UserFBWorkspace/questions/FS1BC2710D1BE0U45692/attempts/20261129T161955490008Z/repo/.userfb-build/install_manifest.txt\"")
endif(NOT EXISTS "/Volumes/UserFBWorkspace/questions/FS1BC2710D1BE0U45692/attempts/20261129T161955490008Z/repo/.userfb-build/install_manifest.txt")

file(READ "/Volumes/UserFBWorkspace/questions/FS1BC2710D1BE0U45692/attempts/20261129T161955490008Z/repo/.userfb-build/install_manifest.txt" files)
string(REGEX REPLACE "\n" ";" files "${files}")
foreach(file ${files})
  message(STATUS "Uninstalling \"$ENV{DESTDIR}${file}\"")
	execute_process(COMMAND rm $ENV{DESTDIR}${file})
endforeach(file)


