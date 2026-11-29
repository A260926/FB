// Copyright 2026 The Manifold Authors.
//
// Licensed under the Apache License, Version 2.0 (the "License");
// you may not use this file except in compliance with the License.
// You may obtain a copy of the License at
//
//      http://www.apache.org/licenses/LICENSE-2.0
//
// Unless required by applicable law or agreed to in writing, software
// distributed under the License is distributed on an "AS IS" BASIS,
// WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
// See the License for the specific language governing permissions and
// limitations under the License.

// Editable CSG example: a base body with a cutter subtracted from it. The
// difference root is materialized first, then both operands are replaced in a
// single batch commit and the new generation is exported as an OBJ carrying the
// regenerated triangles and their per-vertex attributes.

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <iostream>

#include "manifold/editable_csg.h"

using namespace manifold;

namespace {

// One scalar attribute channel so the output carries properties as well as
// positions and triangles.
Manifold WithAttr(Manifold m, double tag) {
  return m.SetProperties(1, [tag](double* out, vec3, const double*) {
    out[0] = tag;
  });
}

void WriteObjWithAttributes(const std::string& path, const MeshGL64& mesh) {
  std::ofstream out(path);
  if (!out) {
    std::cerr << "cannot open " << path << '\n';
    std::exit(1);
  }
  out << "# editable_csg example, numProp=" << mesh.numProp << '\n';
  const size_t numVert = mesh.NumVert();
  const int extra = mesh.numProp - 3;
  for (size_t i = 0; i < numVert; ++i) {
    const size_t off = i * mesh.numProp;
    out << "v " << mesh.vertProperties[off] << ' '
        << mesh.vertProperties[off + 1] << ' '
        << mesh.vertProperties[off + 2] << '\n';
    // Texture-style attribute record, one per vertex, holding every extra
    // property channel (at least one record so faces can reference it).
    out << "vt";
    for (int p = 0; p < std::max(extra, 1); ++p)
      out << ' ' << (extra > 0 ? mesh.vertProperties[off + 3 + p] : 0.0);
    out << '\n';
  }
  for (size_t t = 0; t < mesh.NumTri(); ++t) {
    const size_t a = mesh.triVerts[3 * t] + 1;
    const size_t b = mesh.triVerts[3 * t + 1] + 1;
    const size_t c = mesh.triVerts[3 * t + 2] + 1;
    out << "f " << a << '/' << a << ' ' << b << '/' << b << ' ' << c << '/'
        << c << '\n';
  }
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) {
    std::cerr << "usage: " << argv[0] << " output.obj\n";
    return 2;
  }

  EditableCSG session;

  // Generation 0: a 3x2x2 base body and a 1x1x3 cutter.
  const size_t baseHandle =
      session.Add(WithAttr(Manifold::Cube({3.0, 2.0, 2.0}), 1.0));
  const size_t toolHandle = session.Add(WithAttr(
      Manifold::Cube({1.0, 1.0, 3.0}).Translate({1.0, 0.5, -0.5}), 2.0));

  Manifold root = session.Leaf(baseHandle) - session.Leaf(toolHandle);

  // Materialize the difference root before anything is replaced.
  const EditableCSG::Snapshot first = session.Read(root);
  std::cout << "revision " << first.revision << " triangles "
            << first.value.NumTri() << " volume " << first.value.Volume()
            << '\n';

  // One atomic batch: a larger base body and a wider, repositioned cutter. The
  // new operands differ in topology, emptiness behavior and attribute seams.
  const uint64_t revision = session.Commit(
      {{baseHandle, WithAttr(Manifold::Cube({4.0, 3.0, 2.0}), 3.0)},
       {toolHandle,
        WithAttr(Manifold::Cube({2.0, 1.0, 2.0}).Translate({0.5, 1.0, 0.0}),
                 4.0)}});

  const EditableCSG::Snapshot edited = session.Read(root);
  const MeshGL64 mesh = edited.value.GetMeshGL64();
  WriteObjWithAttributes(argv[1], mesh);

  std::cout << "revision " << revision << " triangles " << mesh.NumTri()
            << " volume " << edited.value.Volume() << " written to "
            << argv[1] << '\n';
  return 0;
}
