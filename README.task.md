Run `bash task_support/run.sh baseline` for the unchanged library baseline.
Implement the feature and examples under the public `task_support/API.md` contract, then run `bash task_support/run.sh target`.
The fixed consumer links only current Sources objects. Candidate checks cannot supply its implementation. Each run rebuilds from this root and removes old artifacts.

## 3D directional reflection (`Hoa_Reflection`)

`Sources/Hoa_Reflection.hpp` / `Hoa_Reflection.cpp` add `hoa::Reflection3d`, a
double-precision processor that consumes the interleaved ACN/SN3D frames of an
`Encoder<Hoa3d, double>` for orders 1 to 5. The existing Encoder, Optim, Wider
and 2D Rotate templates are untouched.

A reflection turns a field `f(u) = sum c_a Y_a(u)` into the spherical L2
projection of `r(u) f(R^-1 u)` onto the current order:

- `R` is the active rotation carried by the unit quaternion
  `ReflectionParameters::rotation` (w, x, y, z); any finite non-zero quaternion
  is normalized during preparation;
- `r(u) = b0 + b1 (v.u) + b2 (v.u)^2` with `v` the normalized
  `ReflectionParameters::direction`; preparation verifies `0 <= r <= 1` over
  the whole sphere (the range of `v.u` is the full interval [-1, 1], so the
  quadratic's endpoints and vertex are checked exactly);
- the full operator matrix, including genuine cross-degree coupling, is built
  by spherical numerical integration in `submit()` only; two independent grids
  are compared and a coefficient disagreement of 2e-8 or more rejects the
  submission. `process()` never allocates, frees memory or integrates.

Each degree `l` has one positive integer delay shared by its `2l+1` components.
Per frame the processor reads the delayed history `z`, emits it as the pure
wet signal and writes the feedback state `s = x + g A z` exactly once, with
`0 <= g < 1`. Input and output may alias. Submissions own their data and never
touch the playing state on failure; a transition of `F` frames cross-fades the
operators with weights `j/F` (j from 1), rejects further submissions while
running, and `F = 0` switches immediately. `reset()` clears the histories and
keeps the final target parameters; zero-frame calls do not advance.

The standalone routine `examples/reflection_render.cpp` takes one CSV output
path and renders the fixed order-1 demo described in `task_support/API.md`.
The numerical contract lives in `checks/reflection_contract.cpp` with the
groups `projection`, `feedback`, `state` and `render`.
