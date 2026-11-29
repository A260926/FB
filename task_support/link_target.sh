#!/bin/bash
set -euo pipefail
prod=gemsiv/nurb_polyg/NurbSampling.cpp
test -s "$prod"
objects=(.task-build/NurbEval.o .task-build/NurbRefine.o .task-build/NurbSubdiv.o .task-build/NurbUtils.o .task-build/GraphicsGems.o .task-build/old_callbacks.o)
c++ -std=c++17 -O2 -I . -I gemsiv/nurb_polyg "$prod" task_support/api_consumer.cpp "${objects[@]}" -lm -o .task-build/api_consumer
.task-build/api_consumer
c++ -std=c++17 -O2 -I . -I gemsiv/nurb_polyg -x c++ task_support/driver.c tests/surface_sampling.cpp -x none "$prod" "${objects[@]}" -lm -o .task-build/target
test -s examples/surface_sampling.cpp
c++ -std=c++17 -O2 -I . -I gemsiv/nurb_polyg "$prod" examples/surface_sampling.cpp "${objects[@]}" -lm -o .task-build/example
c++ -std=c++17 -O2 task_support/verify_ppm.cpp -o .task-build/verify_ppm
rm -f .task-build/surface_sampling.ppm
.task-build/example .task-build/surface_sampling.ppm
.task-build/verify_ppm .task-build/surface_sampling.ppm
