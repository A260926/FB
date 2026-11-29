#!/bin/bash
set -euo pipefail
c++ -std=c++17 -I. examples/return_slots.cpp .task-build/libstackaudit.a -o .task-build/example
rm -f .task-build/demo.out
.task-build/example .task-build/bad.bin > .task-build/demo.out
cat .task-build/demo.out
grep -Fx 'RETURN_DEMO status=Corrupt fault_pc=5 call_pc=6 slot_offset=0 witness=0,5' .task-build/demo.out
