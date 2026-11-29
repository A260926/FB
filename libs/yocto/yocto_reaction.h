//
// # Yocto/Reaction: Surface reaction-diffusion state
//
// Yocto/Reaction implements persistent reaction-diffusion state defined on a
// triangle surface. Concentration is a per-geometric-vertex quantity, so the
// evolution is independent of the UV layout: cutting, rotating or mirroring
// UV islands does not change the simulation. UVs are only used by the baking
// step in `yocto_reaction_bake.h`.
//
// The discrete operators are the standard P1 finite element ones built from
// the original rest surface: an area-lumped mass matrix and the cotangent
// stiffness matrix. Boundary conditions are natural zero-flux conditions;
// disconnected shells do not exchange concentration. Negative cotangent
// weights are kept as assembled and concentrations are never clamped.
//

//
// LICENSE:
//
// Copyright (c) 2016 -- 2022 Fabio Pellacini
//
// Permission is hereby granted, free of charge, to any person obtaining a copy
// of this software and associated documentation files (the "Software"), to deal
// in the Software without restriction, including without limitation the rights
// to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
// copies of the Software, and to permit persons to whom the Software is
// furnished to do so, subject to the following conditions:
//
// The above copyright notice and this permission notice shall be included in
// all copies or substantial portions of the Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
// OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
// SOFTWARE.
//

#ifndef _YOCTO_REACTION_H_
#define _YOCTO_REACTION_H_

// -----------------------------------------------------------------------------
// INCLUDES
// -----------------------------------------------------------------------------

#include <cstddef>
#include <vector>

#include "yocto_shape.h"

// -----------------------------------------------------------------------------
// REACTION DATA
// -----------------------------------------------------------------------------
namespace yocto {

using std::vector;

// Input surface for a reaction-diffusion simulation. Positions and triangles
// define the shared geometry; texcoords and triangles_texcoords define an
// independent per-corner UV layout, with the same indexing rule as
// `shape_data` (UV indices index into `texcoords`).
struct reaction_mesh {
  vector<vec3f> positions           = {};
  vector<vec3i> triangles           = {};
  vector<vec2f> texcoords           = {};
  vector<vec3i> triangles_texcoords = {};
};

// Parameters for a Gray-Scott reaction-diffusion step.
struct reaction_params {
  double dt   = 0.1;
  double du   = 0.16;
  double dv   = 0.08;
  double feed = 0.035;
  double kill = 0.065;
};

// Persistent reaction-diffusion state on a triangle surface. The surface owns
// its geometry, UVs, concentrations and sparse operators; the constructor
// inputs may be destroyed right after construction. Different surfaces share
// no mutable state.
class reaction_surface {
 public:
  // Build the surface and its cached finite-element operators. Throws
  // std::invalid_argument on malformed input.
  reaction_surface(const reaction_mesh& mesh, const vector<double>& u,
      const vector<double>& v);

  // Current concentrations, one entry per geometric vertex.
  const vector<double>& u() const { return _u; }
  const vector<double>& v() const { return _v; }

  // Advance the simulation by `steps` Gray-Scott steps. The whole batch is
  // transactional: on error the state is left exactly as it was before the
  // call. Throws std::invalid_argument for invalid parameters or steps, and
  // std::runtime_error for non-finite intermediate values or a failed solve.
  void advance(const reaction_params& params, int steps);

  // Baking needs read access to the cached geometry and operators. Keeping
  // these const accessors small avoids copying the surface.
  const vector<vec3f>& positions() const { return _positions; }
  const vector<vec3i>& triangles() const { return _triangles; }
  const vector<vec2f>& texcoords() const { return _texcoords; }
  const vector<vec3i>& triangles_texcoords() const {
    return _triangles_texcoords;
  }
  // Flattened per-triangle P1 gradients: 9 doubles per triangle, ordered as
  // g0.x g0.y g0.z g1.x ... g2.z.
  const vector<double>& triangle_gradients() const {
    return _triangle_gradients;
  }

 private:
  // geometry and state
  vector<vec3f> _positions            = {};
  vector<vec3i> _triangles            = {};
  vector<vec2f> _texcoords            = {};
  vector<vec3i> _triangles_texcoords  = {};
  vector<double> _u                   = {};
  vector<double> _v                   = {};

  // cached operators, CSR symmetric stiffness
  vector<double> _mass         = {};
  vector<int>    _row_offsets  = {};
  vector<int>    _col_indices  = {};
  vector<double> _stiffness    = {};
  vector<double> _stiffness_diag = {};

  // flattened P1 gradients, 9 doubles per triangle
  vector<double> _triangle_gradients = {};

  // solver scratch, reused across solves (not part of observable state)
  vector<double> _diag_inv   = {};
  vector<double> _scratch_r  = {};
  vector<double> _scratch_z  = {};
  vector<double> _scratch_p  = {};
  vector<double> _scratch_ap = {};

  void solve_implicit(double coeff, const vector<double>& rhs,
      const vector<double>& guess, vector<double>& result);
  void multiply(
      double coeff, const vector<double>& x, vector<double>& y) const;
  double dot_product(
      const vector<double>& a, const vector<double>& b) const;
};

}  // namespace yocto

#endif
