#!/bin/bash
set -euo pipefail
mkdir -p .task-build
for name in NurbEval NurbRefine NurbSubdiv NurbUtils; do
  cc -std=c99 -O2 -I gemsiv/nurb_polyg -c gemsiv/nurb_polyg/$name.c -o .task-build/$name.o
done
cc -std=c99 -O2 -I . -c GraphicsGems.c -o .task-build/GraphicsGems.o
cc -std=c99 -O2 -I gemsiv/nurb_polyg task_support/baseline.c .task-build/Nurb*.o .task-build/GraphicsGems.o -lm -o .task-build/baseline
cc -std=c99 -O2 -I gemsiv/nurb_polyg -c task_support/old_callbacks.c -o .task-build/old_callbacks.o
