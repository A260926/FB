CPU baseline: bash task_support/run.sh baseline
Target: bash task_support/run.sh target

The runner builds the fixed CPU production sources and embedded enkiTS directly with C++17 and pthread. No GPU, assets, package manager or downloads are used. It uses fresh object compilation on each invocation. The -include cstring flag supplies the standard memcpy declaration without changing upstream sources.

Add Cpp/Source/FlightMedium.h/.cpp and tests/flight_transport.cpp as requested. The header must include Maths.h and vector and declare the exact public API described in the request. The target forcibly includes this header, links the new implementation and a fixed API consumer, then runs laws/segments/transport through task_cases and TASK_CHECK. Each registered case must reach its return and contain a real assertion. The fixed consumer verifies two survival values and invokes the actual disabled-mode single-ray path; it is scaffolding, not a volume implementation. The CPU scene setup/restore and trace-history interface may be designed by the implementer and documented here.

SOURCE_MANIFEST.json records upstream commit, original git modes, blob IDs, SHA256 and omitted files. The complete Cpp/Source tree, embedded dependency notices, and license.md are preserved without production edits. The task support files are provided scaffolding.
