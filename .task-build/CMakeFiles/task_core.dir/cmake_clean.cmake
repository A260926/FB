file(REMOVE_RECURSE
  "libtask_core.a"
  "libtask_core.pdb"
)

# Per-language clean rules from dependency scanning.
foreach(lang C)
  include(CMakeFiles/task_core.dir/cmake_clean_${lang}.cmake OPTIONAL)
endforeach()
