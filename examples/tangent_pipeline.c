// Generates a plane and a torus, runs them through the same operation
// chain as the tangent pipeline test (clone with target reuse, merge,
// unweld, rotate, non-uniform reflecting scale), then writes one
// per-corner record per line to the file named by argv[1]:
//
//   P x y z N x y z UV u v T x y z w
//
// The record count is printed to stdout.

#include "par_shapes.h"
#include <stdio.h>

int main(int argc, char** argv)
{
    par_shapes_mesh* plane;
    par_shapes_mesh* torus;
    par_shapes_mesh* combo;
    FILE* out;
    int i;
    if (argc < 2) {
        fprintf(stderr, "usage: %s <output.txt>\n", argv[0]);
        return 1;
    }
    plane = par_shapes_create_plane(4, 3);
    torus = par_shapes_create_torus(12, 8, 0.35f);
    if (!plane || !torus || !plane->tangents || !torus->tangents) {
        fprintf(stderr, "generation failed\n");
        return 2;
    }

    // clone (reusing a larger target) -> merge -> unweld -> rotate ->
    // non-uniform reflecting scale.
    combo = par_shapes_clone(torus, 0);
    combo = par_shapes_clone(plane, combo);
    par_shapes_merge(combo, torus);
    par_shapes_unweld(combo, true);
    {
        float axis[3] = {0.2672612f, 0.5345225f, 0.8017837f};
        par_shapes_rotate(combo, 0.7f, axis);
    }
    par_shapes_scale(combo, -1.5f, 2.0f, 0.75f);
    if (!combo->tangents || !combo->normals || !combo->tcoords) {
        fprintf(stderr, "pipeline lost tangent frames\n");
        return 3;
    }
    out = fopen(argv[1], "wt");
    if (!out) {
        fprintf(stderr, "cannot open %s\n", argv[1]);
        return 4;
    }
    for (i = 0; i < combo->npoints; i++) {
        float const* p = combo->points + 3 * i;
        float const* n = combo->normals + 3 * i;
        float const* uv = combo->tcoords + 2 * i;
        float const* t = combo->tangents + 4 * i;
        fprintf(out,
            "P %.9g %.9g %.9g N %.9g %.9g %.9g UV %.9g %.9g "
            "T %.9g %.9g %.9g %.9g\n",
            p[0], p[1], p[2], n[0], n[1], n[2], uv[0], uv[1],
            t[0], t[1], t[2], t[3]);
    }
    fclose(out);
    printf("TANGENT_EXAMPLE records=%d\n", combo->npoints);
    par_shapes_free_mesh(combo);
    par_shapes_free_mesh(plane);
    par_shapes_free_mesh(torus);
    return 0;
}
