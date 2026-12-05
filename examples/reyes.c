//=====================================================================
//
// examples/reyes.c - off-screen demo of the Reyes surface pipeline.
//
// Usage: reyes <outdir>
//   Renders a scene with two adjacent displaced bicubic patches and a
//   foreground occluder, once with occlusion culling and once without,
//   and writes <outdir>/culled.ppm, <outdir>/reference.ppm (identical
//   images) and <outdir>/stats.txt.
//
//=====================================================================
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "mini3d.h"
#include "reyes.h"

#define W 256
#define H 256

// A smooth height field the two patches are sampled from, so that the
// shared edge control curves coincide exactly.
static double height(double x) {
    return 4.2 + 0.35 * (x * x) * 0.25;
}

static void make_patch(reyes_patch *p, double x0, double x1,
                       double y0, double y1, double zbase,
                       const double color[3], double amp,
                       unsigned ku, unsigned kv) {
    int i, j;
    memset(p, 0, sizeof(*p));
    for (j = 0; j < 4; j++) {
        for (i = 0; i < 4; i++) {
            double x = x0 + (x1 - x0) * (double)i / 3.0;
            double y = y0 + (y1 - y0) * (double)j / 3.0;
            p->cp[4 * j + i][0] = x;
            p->cp[4 * j + i][1] = y;
            p->cp[4 * j + i][2] = zbase + (height(x) - height(0.0));
        }
    }
    p->color[0] = color[0];
    p->color[1] = color[1];
    p->color[2] = color[2];
    p->amplitude = amp;
    p->ku = ku;
    p->kv = kv;
}

static int write_ppm(const char *path, const device_t *d) {
    FILE *f = fopen(path, "wb");
    int x, y;
    if (!f) return 0;
    fprintf(f, "P6\n%d %d\n255\n", d->width, d->height);
    for (y = 0; y < d->height; y++) {
        for (x = 0; x < d->width; x++) {
            IUINT32 px = d->framebuffer[y][x];
            unsigned char rgb[3];
            rgb[0] = (unsigned char)((px >> 16) & 0xff);
            rgb[1] = (unsigned char)((px >> 8) & 0xff);
            rgb[2] = (unsigned char)(px & 0xff);
            fwrite(rgb, 1, 3, f);
        }
    }
    fclose(f);
    return 1;
}

static size_t covered_pixels(const device_t *d, IUINT32 bg) {
    size_t n = 0;
    int x, y;
    for (y = 0; y < d->height; y++)
        for (x = 0; x < d->width; x++)
            if (d->framebuffer[y][x] != bg) n++;
    return n;
}

static void draw_occluder(device_t *d) {
    // an opaque quad right in front of the surface pair
    vertex_t v[4];
    int i;
    double px[4] = { -1.1, 1.1, 1.1, -1.1 };
    double py[4] = { -0.9, -0.9, 0.9, 0.9 };
    for (i = 0; i < 4; i++) {
        memset(&v[i], 0, sizeof(v[i]));
        v[i].pos.x = (float)px[i];
        v[i].pos.y = (float)py[i];
        v[i].pos.z = 2.0f;
        v[i].pos.w = 1.0f;
        v[i].color.r = 0.85f;
        v[i].color.g = 0.85f;
        v[i].color.b = 0.9f;
    }
    device_draw_primitive(d, &v[0], &v[1], &v[2]);
    device_draw_primitive(d, &v[0], &v[2], &v[3]);
}

int main(int argc, char **argv) {
    const char *outdir = (argc > 1) ? argv[1] : ".";
    char path[1024];
    reyes_patch patches[2];
    reyes_options opt;
    reyes_stats stats[2];
    device_t dev;
    size_t cover;
    int pass, ok = 1, identical;
    FILE *f;
    static IUINT32 fb_ref[W * H];
    static float zb_ref[W * H];

    make_patch(&patches[0], -2.0, 0.0, -1.2, 1.2, 4.0,
               (const double[]){0.75, 0.25, 0.15}, 0.04, 1, 1);
    make_patch(&patches[1], 0.0, 2.0, -1.2, 1.2, 4.0,
               (const double[]){0.15, 0.35, 0.8}, 0.22, 6, 6);
    // shared curved edge: patch0.u=1 with patch1.u=0 (same direction)
    patches[0].edge_id[1] = 7;
    patches[1].edge_id[0] = 7;

    memset(&opt, 0, sizeof(opt));
    opt.max_grid_vertices = 512;
    opt.max_depth = 12;
    opt.max_edge_pixels = 1.5;
    opt.near_z = 1.0;
    opt.far_z = 100.0;
    opt.displacement_axis[0] = 0.0;
    opt.displacement_axis[1] = 0.0;
    opt.displacement_axis[2] = 1.0;
    opt.light_dir[0] = 0.3;
    opt.light_dir[1] = 0.5;
    opt.light_dir[2] = -0.8;
    opt.ambient = 0.25;

    for (pass = 0; pass < 2; pass++) {
        device_init(&dev, W, H, NULL);
        dev.background = 0x101018;
        dev.render_state = RENDER_STATE_COLOR;
        device_clear(&dev, 0);
        // camera: finite rigid-body view, perspective matches near/far
        {
            point_t eye = { 0.0f, 0.4f, -0.5f, 1.0f };
            point_t at  = { 0.0f, 0.0f, 4.0f, 1.0f };
            point_t up  = { 0.0f, 1.0f, 0.0f, 1.0f };
            matrix_set_lookat(&dev.transform.view, &eye, &at, &up);
            matrix_set_perspective(&dev.transform.projection,
                                   3.1415926f * 0.5f, (float)W / (float)H,
                                   (float)opt.near_z, (float)opt.far_z);
            transform_update(&dev.transform);
        }
        // foreground occluder commits its depth first
        draw_occluder(&dev);
        opt.occlusion = (pass == 0);
        memset(&stats[pass], 0, sizeof(stats[pass]));
        if (reyes_render(&dev, patches, 2, &opt, &stats[pass]) != 1) {
            fprintf(stderr, "reyes_render failed (pass %d)\n", pass);
            device_destroy(&dev);
            return 1;
        }
        cover = covered_pixels(&dev, 0x101018);
        if (cover < (size_t)(W * H / 8)) {
            fprintf(stderr, "insufficient surface coverage: %zu\n", cover);
            device_destroy(&dev);
            return 1;
        }
        if (pass == 0) {
            int x, y;
            for (y = 0; y < H; y++)
                for (x = 0; x < W; x++) {
                    fb_ref[y * W + x] = dev.framebuffer[y][x];
                    zb_ref[y * W + x] = dev.zbuffer[y][x];
                }
        } else {
            int x, y;
            for (y = 0; y < H && ok; y++)
                for (x = 0; x < W; x++) {
                    if (dev.framebuffer[y][x] != fb_ref[y * W + x]) ok = 0;
                    if (dev.zbuffer[y][x] != zb_ref[y * W + x]) ok = 0;
                }
        }
        snprintf(path, sizeof(path), "%s/%s", outdir,
                 pass == 0 ? "culled.ppm" : "reference.ppm");
        if (!write_ppm(path, &dev)) {
            fprintf(stderr, "cannot write %s\n", path);
            device_destroy(&dev);
            return 1;
        }
        device_destroy(&dev);
    }
    identical = ok;
    if (!identical) {
        fprintf(stderr, "culled and reference images differ\n");
        return 1;
    }

    snprintf(path, sizeof(path), "%s/stats.txt", outdir);
    f = fopen(path, "w");
    if (!f) return 1;
    fprintf(f, "culled (occlusion=1):\n");
    fprintf(f, "  bound_tests        %zu\n", stats[0].bound_tests);
    fprintf(f, "  split_nodes        %zu\n", stats[0].split_nodes);
    fprintf(f, "  diced_grids        %zu\n", stats[0].diced_grids);
    fprintf(f, "  shaded_vertices    %zu\n", stats[0].shaded_vertices);
    fprintf(f, "  emitted_triangles  %zu\n", stats[0].emitted_triangles);
    fprintf(f, "  occluded_nodes     %zu\n", stats[0].occluded_nodes);
    fprintf(f, "  peak_grid_vertices %zu\n", stats[0].peak_grid_vertices);
    fprintf(f, "  peak_live_vertices %zu\n", stats[0].peak_live_vertices);
    fprintf(f, "reference (occlusion=0):\n");
    fprintf(f, "  bound_tests        %zu\n", stats[1].bound_tests);
    fprintf(f, "  split_nodes        %zu\n", stats[1].split_nodes);
    fprintf(f, "  diced_grids        %zu\n", stats[1].diced_grids);
    fprintf(f, "  shaded_vertices    %zu\n", stats[1].shaded_vertices);
    fprintf(f, "  emitted_triangles  %zu\n", stats[1].emitted_triangles);
    fprintf(f, "  occluded_nodes     %zu\n", stats[1].occluded_nodes);
    fprintf(f, "  peak_grid_vertices %zu\n", stats[1].peak_grid_vertices);
    fprintf(f, "  peak_live_vertices %zu\n", stats[1].peak_live_vertices);
    fprintf(f, "images_identical     %s\n", identical ? "yes" : "no");
    fclose(f);

    // sanity: culling must reduce work but never the image
    if (!(stats[0].emitted_triangles < stats[1].emitted_triangles)) {
        fprintf(stderr, "warning: occlusion did not reduce emitted triangles\n");
    }
    (void)ok;
    return 0;
}
