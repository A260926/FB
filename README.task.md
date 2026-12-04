Run `bash task_support/run.sh baseline` for the unchanged library baseline.
Implement the feature and examples under the public `task_support/API.md` contract, then run `bash task_support/run.sh target`.
The fixed consumer links only current Sources objects. Candidate checks cannot supply its implementation. Each run rebuilds from this root and removes old artifacts.

## 3D directional reflection (`Sources/Hoa_Reflection.hpp` / `.cpp`)

`hoa::Reflection3d` adds a directional, order-truncated 3D reflection tail that
plugs directly into the ACN/SN3D multichannel signal of an
`Encoder<Hoa3d, double>`. Orders 1 to 5 are supported; the existing Encoder,
Optim, Wider and 2D Rotate classes are untouched.

A reflection turns the field `f(u) = sum_a c_a Y_a(u)` into the spherical L2
projection of `r(u) f(R^-1 u)` truncated to the processor order, where:

- `R` is the active rotation given by the unit quaternion `rotation` (w,x,y,z),
- `r(u) = b0 + b1 dot(v,u) + b2 dot(v,u)^2` with the unit direction `v` and
  polynomial coefficients `mask` (b0,b1,b2).

### Parameter preparation (`submit`)

- Finite, non-zero quaternions and directions are normalized before use.
- The mask is checked over the **whole** sphere: since `r` only depends on
  `t = dot(v,u)` and every `t in [-1,1]` is reached on the unit sphere, the
  quadratic `q(t)` is analyzed on `[-1,1]` (endpoints plus its interior vertex)
  rather than sampled at a few directions. Submission fails unless `0 <= r <= 1`.
- The reflection matrix is built once here by Gauss-Legendre spherical
  integration. Invalid parameters, or a submission while a transition is
  running, return `false` and never alter the playing state.
- `submit(params, 0)` switches immediately; `submit(params, F)` cross-fades from
  the current operator to the new one over the next `F` frames using `j/F`
  (`j` counted from 1). New submissions are rejected until the fade completes.

### Audio processing (`process`)

- Each degree `l` has its own positive delay `d_l`, shared by all components of
  that degree. Per frame the pure wet output is the delayed history
  `z_a = s_a[n-d_l]`; the history is then written exactly once as
  `s = x + g A z`, with `0 <= g < 1` and `A` the (possibly cross-faded)
  reflection operator. Histories start at zero.
- In-place input/output is supported. A zero-frame call (null pointers allowed)
  does not advance the state. `reset()` clears the histories and keeps the final
  target parameters.
- `process()` never allocates, frees memory or integrates; all buffers are sized
  from the order and delays only, so memory use is independent of track length.
- Because `0 <= r <= 1` and `A` is an orthogonal projection, feedback contracts
  in the SN3D per-degree energy `sum_a c_a^2 / (2 l_a + 1)`; no per-channel
  clipping is applied.

### Standalone render and contract checks

- `examples/reflection_render.cpp <out.csv>` runs the fixed order-1 demo
  (delays {2,3}, g=0.4, constant 0.5 mask) and writes 64 rows of two-channel
  virtual-microphone PCM at 17-digit precision.
- `checks/reflection_contract.cpp` registers the `projection`, `feedback`,
  `state` and `render` numerical groups. The projection and reference recursions
  use an independent Legendre-based spherical-harmonic implementation rather
  than the production code.

