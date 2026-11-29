# Offline build support

Run `bash task_support/run.sh baseline` from the restored source root. C++23 compiler and POSIX shell required; no packages, image codecs, graphics driver or downloads.

`contract.md` is the public feature contract. The future production headers/sources, `test/CirclePacking_task_test.cpp`, and `examples/circle_packing.cpp` are intentionally absent. Implement them, then run `bash task_support/run.sh target`.

`cases.sh`, `driver.c`, and `check.h` are generated from generic C/C++ runner templates. They require nonempty registrations in all three groups, nonzero actual assertions per case, successful case returns and a final completion record. The outer shell checks the process status and all group records; exiting before the driver completes is a failure.

`target.sh` additionally requires both production modules, links a fixed consumer to call the actual APIs, compiles and runs the new example using a fresh output path, and parses the result through GMesh. It never treats the old baseline as feature success.

Upstream source is unmodified. `build.sh` compiles only the retained CPU dependency closure, including Ply.cpp required by GMesh::read. Source files added under libHh are compiled and linked by the target path. `.task-build` is generated locally; remove it for a clean build. The original SphereMapper files are retained as implementation context for the existing parameterization approach and are not a build dependency.
