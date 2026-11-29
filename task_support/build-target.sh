#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
# TARGET_SOURCES lists the production translation units used by target.cpp.
# Baseline upstream sources can also be included by a test after renaming main.
extra=(fit/dds.cpp)
if [[ -f checks/target-sources.txt ]]; then
  while IFS= read -r file || [[ -n "$file" ]]; do
    [[ -z "$file" || "$file" == \#* ]] && continue
    [[ "$file" != /* && "$file" != *..* && "$file" == *.cpp && -s "$file" ]]
    extra+=("$file")
  done < checks/target-sources.txt
fi
c++ -std=c++11 -O2 -Dcimg_display=0 -I. -Iexternal/glm -Iexternal/CImg task_support/driver.c checks/target.cpp "${extra[@]}" -o .task-build/target
