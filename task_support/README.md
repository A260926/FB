# Local ABI testing support

Run `bash task_support/run.sh baseline` from the restored root for the existing native aggregate call and closure controls. The checked-in configure and Makefile.in files are bootstrap products; replay needs a C compiler, make, a POSIX shell and ordinary system build utilities. No Python or downloads are used.

Implement the new CLI in `testsuite/abi-fuzz/main.c`; additional C files in that directory are compiled automatically. `contract.c` must not define main. Include `task_support/check.h` and provide `task_cases[]` and `task_case_count`, registering `abi_oracle`, `abi_replay` and `abi_reduce`. Use TASK_CHECK at actual assertions, and propagate helper failures. The target runner links helper objects into contract tests and builds `.task-build/abi-fuzz`. After the contract groups it executes a clean 32-case campaign with seed 3016, then reruns the unchanged upstream nested aggregate regression. Missing source, zero cases, unregistered groups, skipped assertions or premature exit are failures.

Run `bash task_support/run.sh target` after implementation. This seed contains no generator, oracle worker, reduction logic or target tests.
