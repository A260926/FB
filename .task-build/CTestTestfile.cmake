# CMake generated Testfile for 
# Source directory: /Volumes/UserFBWorkspace/questions/FSC0FE70656F41U54434/attempts/20261201T161058017077Z/repo
# Build directory: /Volumes/UserFBWorkspace/questions/FSC0FE70656F41U54434/attempts/20261201T161058017077Z/repo/.task-build
# 
# This file includes the relevant testing commands required for 
# testing this directory and lists subdirectories to be tested as well.
add_test(pbrt_unit_test "pbrt_test")
set_tests_properties(pbrt_unit_test PROPERTIES  _BACKTRACE_TRIPLES "/Volumes/UserFBWorkspace/questions/FSC0FE70656F41U54434/attempts/20261201T161058017077Z/repo/CMakeLists.txt;559;ADD_TEST;/Volumes/UserFBWorkspace/questions/FSC0FE70656F41U54434/attempts/20261201T161058017077Z/repo/CMakeLists.txt;0;")
subdirs("src/ext/openexr")
subdirs("src/ext/glog")
subdirs("src/ext/ptex")
