Run baseline install and command separately as recorded in baseline.json. See task_support/API.md for the narrow public entry and demo contract.
`bash task_support/run.sh target` performs a fresh native build from this root, then runs separately linked fixed consumer, demo artifact readback, and candidate tests.

Curved-cage implementation and consumers added by this task:
- `opennurbs_curvedcage.h` / `opennurbs_curvedcage.cpp`: production `ON_CurvedCageBinding` (whole-cube interval/Krawczyk inverse certification, owned rest data, cofactor normals, independent output mesh). Wired into the root `CMakeLists.txt` and `makefile` source lists.
- `examples/curvedcage_demo.cpp`: standalone routine taking one output path; binds the fixed `task_support/cage_fixture.h` rest/target cages and mesh, then writes exactly the deformed version-80 mesh.
- `tests/curvedcage_contract.cpp`: `inverse`, `differential`, `mesh` groups registered through `task_support/check.h` (no `main`); the `mesh` group writes and reads back `.task-build/curvedcage.3dm`.
No feature implementation is supplied by the fixed fixtures; they only construct polynomial data and direct expected coordinates.
