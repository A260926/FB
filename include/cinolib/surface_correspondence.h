/********************************************************************************
*  This file is part of CinoLib                                                 *
*  Copyright(C) 2016: Marco Livesu                                              *
*                                                                               *
*  The MIT License                                                              *
*                                                                               *
*  Permission is hereby granted, free of charge, to any person obtaining a      *
*  copy of this software and associated documentation files (the "Software"),   *
*  to deal in the Software without restriction, including without limitation    *
*  the rights to use, copy, modify, merge, publish, distribute, sublicense,     *
*  and/or sell copies of the Software, and to permit persons to whom the        *
*  Software is furnished to do so, subject to the following conditions:         *
*                                                                               *
*  The above copyright notice and this permission notice shall be included in   *
*  all copies or substantial portions of the Software.                          *
*                                                                               *
*  THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR   *
*  IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,     *
*  FITNESS FOR A PARTICULAR PURPOSE AND NON INFRINGEMENT. IN NO EVENT SHALL THE *
*  AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER       *
*  LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING      *
*  FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS *
*  IN THE SOFTWARE.                                                             *
*********************************************************************************/
#ifndef CINO_SURFACE_CORRESPONDENCE_H
#define CINO_SURFACE_CORRESPONDENCE_H

#include <array>
#include <sys/types.h>
#include <vector>

#include <cinolib/meshes/trimesh.h>

namespace cinolib
{

// A point on a triangle surface, expressed as three barycentric weights
// aligned with the corner order (poly_vert_id offset 0,1,2) of `face`.
struct BarycentricVertex
{
    BarycentricVertex() : face(0) { w[0]=w[1]=w[2]=0.0; }
    BarycentricVertex(const uint face, const double w0, const double w1, const double w2)
        : face(face) { w[0]=w0; w[1]=w1; w[2]=w2; }

    uint   face;
    double w[3];
};

// One element of the local piecewise affine bijection. The patch is a
// triangle fully contained in one source face and in one current face:
// its three source-side corners live on `source_face`, its three
// current-side corners live on `current_face`. The two corner triples are
// ordered like the corners of the respective mesh faces. Patches partition
// every source face and every current face without overlap or gaps.
struct CorrespondencePatch
{
    uint               source_face  = 0;
    uint               current_face = 0;
    BarycentricVertex  source[3];
    BarycentricVertex current[3];
};

// Result of a surface query: a face id plus the three barycentric weights
// ordered like that face's corners.
struct SurfaceLocation
{
    uint   face = 0;
    double bary[3] = {0.0, 0.0, 0.0};
};

/*
 * SurfaceCorrespondence owns an independent copy of a triangle surface and
 * tracks a bijective correspondence between the immutable original surface
 * and the progressively collapsed current surface. Mesh reduction reuses the
 * stock Trimesh::edge_collapse (link condition + geometric admission); every
 * accepted collapse extends the correspondence only inside the two endpoint
 * face stars, by overlaying two flip-free planar parametrizations of the
 * same disk. No spatial nearest-face search is ever used.
 *
 * Source face ids are the dense ids of the mesh given at construction time
 * and never change. Current face ids are always the dense ids of mesh().
 * Points resting on a mesh edge (hence belonging to multiple faces) resolve
 * to the smallest admissible target face id, independently of the starting
 * representation.
 */
class SurfaceCorrespondence
{
    public:

        explicit SurfaceCorrespondence(const Trimesh<> & source);

        // the reduced mesh (dense ids used by current_face and query answers)
        const Trimesh<> & mesh() const { return cur_; }

        // the immutable mesh passed at construction (dense source ids)
        const Trimesh<> & source_mesh() const { return src_; }

        // Attempt an edge collapse on mesh(). Returns false (without changing
        // the mesh, the patches or the queries) when the edge is incident to
        // a boundary vertex, the stock topological/geometric checks fail, or
        // the local disk parametrization/overlay would not be a valid
        // orientation-preserving bijection. Bad eid / lambda throw.
        bool collapse(const uint eid, const double lambda);

        // Map a point expressed on a source face to the current surface.
        SurfaceLocation toCurrent(const uint source_face, const double bary[3]) const;
        SurfaceLocation toCurrent(const uint source_face, const std::array<double,3> & bary) const;

        // Map a point expressed on a current face back to the source surface.
        SurfaceLocation toSource(const uint current_face, const double bary[3]) const;
        SurfaceLocation toSource(const uint current_face, const std::array<double,3> & bary) const;

        // Read-only snapshot of the full patch partition.
        std::vector<CorrespondencePatch> patches() const;

        uint num_source_faces()  const { return src_.num_polys(); }
        uint num_current_faces() const { return cur_.num_polys(); }

    private:

        struct Slot
        {
            CorrespondencePatch patch;
            bool                alive = false;
        };

        Trimesh<>                          src_;
        Trimesh<>                          cur_;
        std::vector<Slot>                  slots_;
        std::vector<uint>                  free_slots_;

        // per-face slot indices, rebuilt locally after every accepted collapse
        std::vector<std::vector<uint>>     src_face_patches_;
        std::vector<std::vector<uint>>     cur_face_patches_;

        void validate_bary(const uint face, const double bary[3]) const;

        SurfaceLocation canonicalize_current(uint face, const double bary[3]) const;
        SurfaceLocation canonicalize_source (uint face, const double bary[3]) const;
};

}

#endif // CINO_SURFACE_CORRESPONDENCE_H
