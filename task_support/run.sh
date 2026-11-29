#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s task_tests/texture_labels.cpp; fi
bash task_support/build_core.sh
c++ -std=c++11 -O1 -Iinclude -I. task_support/baseline.cpp .task-build/libtrimesh.a -o .task-build/baseline
if [[ $mode == target ]]; then
  test -s include/TextureLabelPlan.h
test -s libsrc/texture_label_graph.cc
test -s libsrc/texture_label_solve.cc
test -s examples/texture_labels.cpp
c++ -std=c++11 -O1 -Iinclude -I. -include include/TextureLabelPlan.h -c libsrc/texture_label_graph.cc -o .task-build/label_graph.o
c++ -std=c++11 -O1 -Iinclude -I. -include include/TextureLabelPlan.h -c libsrc/texture_label_solve.cc -o .task-build/label_solve.o
c++ -std=c++11 -O1 -Iinclude -I. -include include/TextureLabelPlan.h task_support/api_consumer.cpp .task-build/label_graph.o .task-build/label_solve.o .task-build/libtrimesh.a -o .task-build/api-consumer
.task-build/api-consumer
c++ -std=c++11 -I. -x c++ -c task_support/driver.c -o .task-build/driver.o
c++ -std=c++11 -O1 -Iinclude -I. -include include/TextureLabelPlan.h task_tests/texture_labels.cpp .task-build/driver.o .task-build/label_graph.o .task-build/label_solve.o .task-build/libtrimesh.a -o .task-build/target
c++ -std=c++11 -O1 -Iinclude -I. -include include/TextureLabelPlan.h examples/texture_labels.cpp .task-build/label_graph.o .task-build/label_solve.o .task-build/libtrimesh.a -o .task-build/example
example_dir=$(mktemp -d .task-build/example.XXXXXX)
.task-build/example "$example_dir"
for name in chart_0.ppm chart_1.ppm; do
  test -s "$example_dir/$name"
  awk '{sub(/#.*/, "");for(i=1;i<=NF;i++){n++;if(n==1){if($i!="P3")bad=1}else if(n<=4){if($i!~/^[0-9]+$/)bad=1;if(n==2)w=$i+0;if(n==3)h=$i+0;if(n==4)m=$i+0}else{if($i!~/^[0-9]+$/||$i+0>m)bad=1}}} END{if(bad||w<1||h<1||m<1||m>65535||n!=4+3*w*h)exit 1}' "$example_dir/$name"
done
test -s "$example_dir/report.txt"
awk '$1=="nodes"{n=$2+0} $1=="initial_energy"{a=$2+0;s=1} $1=="final_energy"{b=$2+0;t=1} $1=="converged"&&$2==1{c=1} END{exit !(n>0&&s&&t&&c&&b>=0&&b<a)}' "$example_dir/report.txt"
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in graph expansion iteration ownership; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
.task-build/baseline
