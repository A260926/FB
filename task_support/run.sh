#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s tests/reaction_cases.cpp; fi
mkdir -p .task-build
for unit in yocto_shape yocto_scene yocto_image yocto_modelio; do
 c++ -std=c++17 -O0 -pthread -Ilibs/yocto -Iexts/stb_image -Iexts/fast_float/include -c libs/yocto/${unit}.cpp -o .task-build/${unit}.o
done
c++ -std=c++17 -O0 -Iexts/stb_image/stb_image -c exts/stb_image/stb_image/stb_image.cpp -o .task-build/stb.o
ar rcs .task-build/original.a .task-build/yocto_shape.o .task-build/yocto_scene.o .task-build/yocto_image.o .task-build/yocto_modelio.o .task-build/stb.o
if [[ $mode == target ]]; then
  test -s libs/yocto/yocto_reaction.h
test -s libs/yocto/yocto_reaction.cpp
test -s libs/yocto/yocto_reaction_bake.h
test -s libs/yocto/yocto_reaction_bake.cpp
test -s examples/reaction_texture.cpp
c++ -std=c++17 -O0 -pthread -I. -Ilibs/yocto -include libs/yocto/yocto_reaction.h -include libs/yocto/yocto_reaction_bake.h -c libs/yocto/yocto_reaction.cpp -o .task-build/reaction.o
c++ -std=c++17 -O0 -pthread -I. -Ilibs/yocto -include libs/yocto/yocto_reaction.h -include libs/yocto/yocto_reaction_bake.h -c libs/yocto/yocto_reaction_bake.cpp -o .task-build/bake.o
c++ -std=c++17 -O0 -pthread -I. -Ilibs/yocto task_support/probe.cpp .task-build/reaction.o .task-build/bake.o .task-build/original.a -o .task-build/probe
.task-build/probe
c++ -std=c++17 -O0 -pthread -I. -Ilibs/yocto -x c++ task_support/driver.c tests/reaction_cases.cpp -x none .task-build/reaction.o .task-build/bake.o .task-build/original.a -o .task-build/target
c++ -std=c++17 -O0 -pthread -I. -Ilibs/yocto examples/reaction_texture.cpp .task-build/reaction.o .task-build/bake.o .task-build/original.a -o .task-build/example
output_dir=$(mktemp -d "${TMPDIR:-/tmp}/reaction.XXXXXX")
.task-build/example "$output_dir/reaction.ppm"
c++ -std=c++17 task_support/ppm_check.cpp -o .task-build/ppm-check
.task-build/ppm-check "$output_dir/reaction.ppm"
  output_log=$(mktemp "${TMPDIR:-/tmp}/reaction-log.XXXXXX")
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in diffusion reaction baking state; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
if [[ $mode == baseline ]]; then
 c++ -std=c++17 -O0 -pthread -Ilibs/yocto task_support/baseline.cpp .task-build/original.a -o .task-build/baseline
 .task-build/baseline
fi
