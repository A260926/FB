//
// # Yocto/Reaction-Bake: Texture baking for surface reactions
//
// Yocto/Reaction-Bake converts a persistent `reaction_surface` into a linear
// concentration texture and a tangent-space normal texture. Baked normals come
// from the piecewise-linear surface gradient of the concentration and are
// encoded so that Yocto's `eval_normalmap` reconstructs the same world normal.
// UVs are used only here and never feed back into the simulation.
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

#ifndef _YOCTO_REACTION_BAKE_H_
#define _YOCTO_REACTION_BAKE_H_

// -----------------------------------------------------------------------------
// INCLUDES
// -----------------------------------------------------------------------------

#include "yocto_reaction.h"
#include "yocto_scene.h"

// -----------------------------------------------------------------------------
// REACTION BAKING
// -----------------------------------------------------------------------------
namespace yocto {

// Baked reaction textures. Both textures use linear float data with nearest
// filtering and clamped addressing so that lookups at pixel centers are exact.
struct reaction_textures {
  texture_data concentration = {};  // RGB = (u,u,u), A = 1
  texture_data normal        = {};  // tangent-space normal encoded as (n+1)/2
};

// Bake the surface state into textures of the given size. Pixels whose center
// lies inside a UV triangle get the barycentric concentration and the normal
// derived from the face's concentration gradient; uncovered pixels are
// transparent. Throws std::invalid_argument for invalid sizes, a non-finite
// height scale, or any positive-area UV overlap. The surface is not modified.
reaction_textures bake_reaction(const reaction_surface& surface, int width,
    int height, double height_scale);

}  // namespace yocto

#endif
