# MikkTSpace
A common standard for tangent space used in baking tools to produce normal maps.

More information can be found at http://www.mikktspace.com/.

## Incremental edit session (added)

This distribution adds an incremental, editable tangent-space session on top of
the original offline entry points. The original `mikktspace.h`/`mikktspace.c`
and the `genTangSpace` / `genTangSpaceDefault` callbacks remain source and ABI
compatible; the new code lives in `mikktspace_edit.h` / `mikktspace_edit.c` and
in the shared-stage helpers `mikktspace_edit_internal.h`.

### Public interface

See `mikktspace_edit.h`. A session owns a copy of every `MikkEditFace` and of
every emitted `MikkEditTangent`. `mikk_edit_update` replaces whole face records
(face number and corner count are immutable; duplicate face numbers in a batch
take the last entry) and re-evaluates only the affected local closure.

### Shared production stages

`mikktspace.c` now exposes the exact arithmetic stages it always used, so the
edit path can never drift into a different algorithm:

* `mikk_core_tri_info` – the `InitTriInfo` first-order derivative / magnitude /
  orientation stage.
* `mikk_core_quad_diag_02` – the `GenerateInitialVerticesIndexList` quad
  diagonal rule (UV diagonal length first, positions only to break an exact tie).
* `mikk_core_tex_area` – `CalcTexArea`.
* `mikk_core_project_normalize` – normal projection used when comparing
  derivative directions.
* `mikk_core_eval_contrib` – one `EvalTspace` corner contribution.
* `mikk_core_avg_tspace` – `AvgTSpace` quad averaging (including the
  "identical inputs are copied verbatim" special case).

The offline path calls the same helpers internally, so `genTangSpace` results
are unchanged.

### Where the trace hook fires

`MIKK_EDIT_TRACE(original_face)` is invoked from `ed_process_key_good` in
`mikktspace_edit.c`, immediately after a face's subtriangle enters the group
selection / tangent evaluation stage (`GenerateTSpaces` analogue), and from
`ed_recompute_face_state` when a changed face enters the triangle-attribute
stage (`InitTriInfo` analogue). Every entry is recorded, so
`mikk_edit_last_update()->evaluated_faces` is the sorted, de-duplicated set of
original faces that actually entered those stages. Quad faces are recorded once
even though both subtriangles are evaluated. When `MIKK_EDIT_TRACE` is not
defined, the library has no external dependency.

### Result pointer lifetime and floating-point comparison

`mikk_edit_get` copies a full corner record out; the returned `MikkEditStats`
pointer (and its `evaluated_faces` / `published_faces` arrays) stays valid until
the next successful update or `mikk_edit_free`. Packed values are compared with
the tolerances from the contract: tangent and bitangent components within
`5e-6`, `mag_s`/`mag_t` within `5e-6 * max(1, |reference|)`, and `orientation`
exactly. `+0.0` and `-0.0` compare equal when deciding whether a face record
changed.

### Building and testing

```
bash task_support/run.sh baseline   # original entry point only
bash task_support/run.sh target     # API consumer, tests and example
```

`test/edit.c` registers `equivalence`, `dependencies`, `locality` and
`transaction` cases. Reference results are collected independently through the
original `m_setTSpace` callback and compared on every field. `examples/edit.c`
builds a mesh with a mirror seam, performs one edit, writes each corner's full
tangent record to the path in `argv[1]`, and prints the evaluated/published face
lists.
