#!/bin/bash
set -euo pipefail
for file in transport.cpp volume_preview.cpp; do test -s "$file"; done
c++ -std=c++17 -O2 -I . transport.cpp volume_preview.cpp task_support/api_consumer.cpp -o .task-build/api_consumer
.task-build/api_consumer
c++ -std=c++17 -O2 -I . -x c++ task_support/driver.c tests/transport.cpp -x none transport.cpp volume_preview.cpp -o .task-build/target
test -s examples/transport_preview.cpp
c++ -std=c++17 -O2 -I . transport.cpp volume_preview.cpp examples/transport_preview.cpp -o .task-build/example
c++ -std=c++17 -O2 -I . transport.cpp volume_preview.cpp tinykaboom.cpp -o .task-build/tinykaboom
c++ -std=c++17 -O2 task_support/verify_ppm.cpp -o .task-build/verify_ppm
rm -f .task-build/transport.ppm .task-build/transport_single.ppm
.task-build/tinykaboom --transport .task-build/transport.ppm
.task-build/example .task-build/transport_single.ppm
.task-build/verify_ppm .task-build/transport.ppm
.task-build/verify_ppm .task-build/transport_single.ppm
if cmp -s .task-build/transport.ppm .task-build/transport_single.ppm; then exit 8; fi
