# Terminal capture workspace

Original FTXUI C++ source subset, pinned MIT license. C++20, CMake, native threads and the system C++ standard library are the only adopted runtime/build dependencies. No GoogleTest is used.

Run `bash task_support/run.sh baseline` for existing App capture exclusion, component dispatch/detachment and actual Screen text drawing. `bash task_support/run.sh target` also links tests/capture_dispatch.cpp against the production static libraries and runs the fixed App API consumer and examples/capture_drag.cpp --replay. New tests register task_cases in routing, topology and reentrant groups using TASK_CHECK from task_support/check.h; every case must execute checks and return zero. Missing or empty groups, no assertions, early process exit and nonzero results fail. The requested DispatchEvent and owner-aware capture functionality are absent.

fixtures/drag-session.txt is normal example input. The new example should parse its press/move/release lines and drive real production event dispatch. Existing terminal App loop and Screen rendering remain available; GoogleTest/fuzzer/docs/example builds are disabled for this offline workspace. Update this README with the new public API and its lifecycle.
