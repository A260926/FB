The baseline encodes a deterministic 96x64 4:2:2 10-bit frame through
`oapve_encode`, then reads its primary-frame PBU through `oapvd_decode_frame`.
It compares every sample with the encoder's reconstruction, checks a known
512-valued patch and all sample ranges, and checks six tile ranges.
It proves the existing codec works, without exercising any crop API.

`normal.pbu` is this normal encoded frame, QP 12 for all three components,
32x32 source tiles, group ID 7. It begins at the PBU header; no size or AU
prefix is included. The fixture contains no frame hash or other metadata.

Use `bash task_support/run.sh baseline` initially.
After implementing the crop API, CMake example target and new C cases, run
`bash task_support/target.sh`. The test driver expects the groups
coefficient_lattice, retile_entropy, frame_contract. Each group must register
at least one named case, perform TASK_CHECK comparisons and return zero only
on success. The fixed driver owns main. Missing/empty cases and early exits
are errors. Additional C test sources can be added to the link line in
run.sh if necessary; preserve the group and completion checks.

The final command also builds CMake target `oapv_app_crop`, calls it on the
normal fixture, decodes both PBUs through the existing decoder and compares
all 4,096 output samples with the source crop. The generated output must
have exactly four contiguous tiles and the correct PBU size.

Build requirements: C99 compiler, CMake, make or another CMake generator,
POSIX threads and the system math library. No downloads are performed.
Upstream large test media was omitted; its original CMake test definitions
remain in the source, but ENABLE_TESTS is OFF here. The task's normal
baseline and future checks are self-contained. Normal build artifacts live
under .task-build and do not belong in the source snapshot.
