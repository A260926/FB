#!/bin/bash
set -euo pipefail
bash checks/run-decode-consumers.sh
test -s analysis/fence_audit.h
test -s analysis/fence_audit.cpp
objects=(.task-build/riscv-disas.o)
while IFS= read -r file; do
  obj=".task-build/analysis-${#objects[@]}.o"
  c++ -std=c++17 -O1 -g -I. -Isrc -c "$file" -o "$obj"
  objects+=("$obj")
done < <(find analysis -type f -name '*.cpp' | LC_ALL=C sort)
rm -f .task-build/librv-audit.a
ar rcs .task-build/librv-audit.a "${objects[@]}"
c++ -std=c++17 -O1 -g -I. -Isrc -x c++ -c task_support/driver.c -o .task-build/driver.o
c++ -std=c++17 -O1 -g -I. -Isrc tests/coherence_cases.cpp .task-build/driver.o .task-build/librv-audit.a -o .task-build/target
c++ -std=c++17 -O1 -g -I. -Isrc checks/api_consumer.cpp .task-build/librv-audit.a -o .task-build/api-consumer
.task-build/api-consumer
