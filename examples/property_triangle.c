/*
 * examples/property_triangle.c
 *
 * Loads fixtures/property.gltf through the KHR_animation_pointer property
 * plan, samples clip 0 at t = 0, 1, 2 seconds, and feeds the resulting
 * tg3_material_uniforms (baseColorFactor + roughness) and
 * tg3_camera_uniforms (column-major projection) into a tiny CPU triangle
 * projection + shading pipeline.
 *
 * The SAME asymmetric view-space triangle is rasterized for every frame;
 * only the animated material factors and camera projection change, so the
 * three output PPMs (.task-build/property0.ppm .. property2.ppm) genuinely
 * consume the new plan results.
 *
 * Build (from the repository root, as task_support/run.sh target does):
 *   cc -std=c11 -O2 -I. examples/property_triangle.c \
 *      tinygltf_animation_properties.c .task-build/tinygltf.o -lm \
 *      -o .task-build/example && .task-build/example
 */

#include "tinygltf_animation_properties.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>

#define W 256
#define H 256

/* The one fixed, asymmetric triangle in camera/view space. The camera sits
 * at the origin looking down -Z (glTF/OpenGL convention); all vertices are
 * in front of the near plane (z = -1.2, znear = 0.1). */
static const double TRI[3][3] = {
    {-0.90, -0.35, -1.20}, /* A: lower-left-ish */
    { 0.80, -0.25, -1.20}, /* B: lower-right, different height */
    { 0.15,  0.45, -1.20}, /* C: upper, off-centre -> asymmetric */
};

static unsigned char *read_file_candidates(const char *rel, size_t *out_n) {
    const char *paths[3];
    char alt[512];
    FILE *f;
    long n;
    unsigned char *buf;
    paths[0] = rel;
    snprintf(alt, sizeof(alt), "../%s", rel);
    paths[1] = alt;
    paths[2] = NULL;
    for (int i = 0; paths[i]; ++i) {
        f = fopen(paths[i], "rb");
        if (!f) continue;
        if (fseek(f, 0, SEEK_END) != 0) { fclose(f); continue; }
        n = ftell(f);
        if (n < 0) { fclose(f); continue; }
        rewind(f);
        buf = (unsigned char *)malloc((size_t)n + 1);
        if (!buf) { fclose(f); return NULL; }
        if (fread(buf, 1, (size_t)n, f) != (size_t)n) {
            free(buf);
            fclose(f);
            return NULL;
        }
        fclose(f);
        buf[n] = 0;
        *out_n = (size_t)n;
        return buf;
    }
    return NULL;
}

/* Column-major 4x4 matrix (m[col*4+row]) times vec4 (x,y,z,1). */
static void transform_project(const double m[16], const double p[3],
                              double ndc[3], double *clip_w) {
    double x = p[0], y = p[1], z = p[2];
    double cx = m[0] * x + m[4] * y + m[8]  * z + m[12];
    double cy = m[1] * x + m[5] * y + m[9]  * z + m[13];
    double cz = m[2] * x + m[6] * y + m[10] * z + m[14];
    double cw = m[3] * x + m[7] * y + m[11] * z + m[15];
    *clip_w = cw;
    ndc[0] = cx / cw;
    ndc[1] = cy / cw;
    ndc[2] = cz / cw;
}

static double clamp01(double x) {
    if (x < 0.0) return 0.0;
    if (x > 1.0) return 1.0;
    return x;
}

static unsigned char gamma_byte(double linear) {
    double g = pow(clamp01(linear), 1.0 / 2.2);
    int v = (int)(g * 255.0 + 0.5);
    if (v < 0) v = 0;
    if (v > 255) v = 255;
    return (unsigned char)v;
}

/* Simple CPU shading: diffuse + roughness-modulated ambient and a
 * roughness-dependent Blinn-Phong highlight. Consumes baseColorFactor and
 * roughnessFactor from the sampled material uniform. */
static void shade_pixel(const tg3_material_uniforms *mat,
                        double nx, double ny, double nz,
                        double out_rgb[3]) {
    /* Fixed key light direction (surface -> light), slightly toward the
     * camera side because the triangle faces +Z. */
    double lx = 0.35, ly = 0.55, lz = 0.76;
    double ll = sqrt(lx * lx + ly * ly + lz * lz);
    lx /= ll; ly /= ll; lz /= ll;
    double diff = nx * lx + ny * ly + nz * lz;
    if (diff < 0.0) diff = 0.0;
    double lit = 0.45 + 0.55 * diff;
    lit *= (1.0 - 0.25 * mat->roughness_factor);

    /* View direction is +Z (camera at origin). */
    double hx = lx, hy = ly, hz = lz + 1.0;
    double hl = sqrt(hx * hx + hy * hy + hz * hz);
    hx /= hl; hy /= hl; hz /= hl;
    double ndoth = nx * hx + ny * hy + nz * hz;
    if (ndoth < 0.0) ndoth = 0.0;
    double shininess = 2.0 + 60.0 * (1.0 - mat->roughness_factor);
    double spec = pow(ndoth, shininess) * (1.0 - mat->roughness_factor) * 0.35;

    for (int c = 0; c < 3; ++c) {
        double base = mat->base_color_factor[c]; /* RGBA, RGB used */
        out_rgb[c] = clamp01(base * lit + spec);
    }
}

static int write_ppm(const char *path, const unsigned char *rgb) {
    FILE *f = fopen(path, "wb");
    if (!f) {
        fprintf(stderr, "example: cannot open %s for writing\n", path);
        return -1;
    }
    if (fprintf(f, "P6\n%d %d\n255\n", W, H) < 0) { fclose(f); return -1; }
    if (fwrite(rgb, 1, (size_t)W * H * 3, f) != (size_t)W * H * 3) {
        fclose(f);
        return -1;
    }
    if (fclose(f) != 0) return -1;
    return 0;
}

/* Rasterize the fixed triangle with the frame's projection and material. */
static int render_frame(const tg3_property_frame *frame, int frame_index,
                        const double times[3], double bbox_out[4]) {
    unsigned char *rgb = (unsigned char *)malloc((size_t)W * H * 3);
    double sx[3], sy[3];
    double minx = 1e9, maxx = -1e9, miny = 1e9, maxy = -1e9;
    int x0, y0, x1, y1;
    int px, py;
    const tg3_camera_uniforms *cam = &frame->cameras[0];
    const tg3_material_uniforms *mat = &frame->materials[0];

    if (!rgb) {
        fprintf(stderr, "example: OOM framebuffer\n");
        return -1;
    }
    /* Background: dark blue-grey. */
    for (size_t i = 0; i < (size_t)W * H; ++i) {
        rgb[i * 3 + 0] = 18;
        rgb[i * 3 + 1] = 20;
        rgb[i * 3 + 2] = 28;
    }

    /* Project the fixed asymmetric triangle with the sampled projection and
     * map NDC to PPM pixel coordinates (y flipped; PPM origin is top-left). */
    for (int v = 0; v < 3; ++v) {
        double n[3], w;
        transform_project(cam->projection, TRI[v], n, &w);
        if (!(w > 0.0)) {
            fprintf(stderr, "example: triangle vertex %d behind camera (w=%g)\n",
                    v, w);
            free(rgb);
            return -1;
        }
        sx[v] = (n[0] * 0.5 + 0.5) * (double)W;
        sy[v] = (1.0 - (n[1] * 0.5 + 0.5)) * (double)H;
        if (sx[v] < minx) minx = sx[v];
        if (sx[v] > maxx) maxx = sx[v];
        if (sy[v] < miny) miny = sy[v];
        if (sy[v] > maxy) maxy = sy[v];
    }
    bbox_out[0] = minx; bbox_out[1] = miny;
    bbox_out[2] = maxx; bbox_out[3] = maxy;

    x0 = (int)floor(minx); if (x0 < 0) x0 = 0;
    y0 = (int)floor(miny); if (y0 < 0) y0 = 0;
    x1 = (int)ceil(maxx);  if (x1 > W - 1) x1 = W - 1;
    y1 = (int)ceil(maxy);  if (y1 > H - 1) y1 = H - 1;

    /* Flat geometric normal of the fixed triangle (same positions every
     * frame), pointing toward +Z / the camera. */
    {
        double ax = TRI[1][0] - TRI[0][0];
        double ay = TRI[1][1] - TRI[0][1];
        double az = TRI[1][2] - TRI[0][2];
        double bx = TRI[2][0] - TRI[0][0];
        double by = TRI[2][1] - TRI[0][1];
        double bz = TRI[2][2] - TRI[0][2];
        double nx = ay * bz - az * by;
        double ny = az * bx - ax * bz;
        double nz = ax * by - ay * bx;
        double nl = sqrt(nx * nx + ny * ny + nz * nz);
        nx /= nl; ny /= nl; nz /= nl;

        double den = (sy[1] - sy[2]) * (sx[0] - sx[2]) +
                     (sx[2] - sx[1]) * (sy[0] - sy[2]);
        if (fabs(den) < 1e-12) {
            fprintf(stderr, "example: degenerate projected triangle\n");
            free(rgb);
            return -1;
        }

        for (py = y0; py <= y1; ++py) {
            for (px = x0; px <= x1; ++px) {
                double pcx = (double)px + 0.5;
                double pcy = (double)py + 0.5;
                double wA = ((sy[1] - sy[2]) * (pcx - sx[2]) +
                             (sx[2] - sx[1]) * (pcy - sy[2])) / den;
                double wB = ((sy[2] - sy[0]) * (pcx - sx[2]) +
                             (sx[0] - sx[2]) * (pcy - sy[2])) / den;
                double wC = 1.0 - wA - wB;
                if (wA < -1e-6 || wB < -1e-6 || wC < -1e-6) continue;

                double lin[3];
                unsigned char *pxl = &rgb[((size_t)py * W + px) * 3];
                shade_pixel(mat, nx, ny, nz, lin);
                pxl[0] = gamma_byte(lin[0]);
                pxl[1] = gamma_byte(lin[1]);
                pxl[2] = gamma_byte(lin[2]);
            }
        }
    }

    {
        char path[128];
        snprintf(path, sizeof(path), ".task-build/property%d.ppm", frame_index);
        if (write_ppm(path, rgb) != 0) {
            free(rgb);
            return -1;
        }
        printf("EXAMPLE frame t=%.0f -> %s (%.0fx%.0f PPM)\n",
               times[frame_index], path, (double)W, (double)H);
    }

    /* Report what the new plan results actually are at this frame. */
    printf("  baseColorFactor=(%.4f, %.4f, %.4f, %.4f) "
           "metallic=%.3f roughness=%.4f proj[5]=%.6f proj[0]=%.6f\n",
           mat->base_color_factor[0], mat->base_color_factor[1],
           mat->base_color_factor[2], mat->base_color_factor[3],
           mat->metallic_factor, mat->roughness_factor,
           cam->projection[5], cam->projection[0]);
    printf("  projected screen vertices: A=(%.1f,%.1f) B=(%.1f,%.1f) "
           "C=(%.1f,%.1f) bbox=[%.1f,%.1f..%.1f,%.1f]\n",
           sx[0], sy[0], sx[1], sy[1], sx[2], sy[2],
           bbox_out[0], bbox_out[1], bbox_out[2], bbox_out[3]);

    free(rgb);
    return 0;
}

int main(void) {
    size_t n = 0;
    unsigned char *json;
    tg3_error_stack errors;
    tg3_property_plan *plan = NULL;
    tg3_property_frame frame;
    static const double times[3] = {0.0, 1.0, 2.0};
    double bbox[3][4];
    int i;
    int rc = 0;

    mkdir(".task-build", 0755); /* exists under run.sh; EEXIST is fine */

    json = read_file_candidates("fixtures/property.gltf", &n);
    if (!json) {
        fprintf(stderr, "example: cannot read fixtures/property.gltf\n");
        return 1;
    }

    tg3_error_stack_init(&errors);
    if (tg3_property_plan_create(json, n, NULL, &plan, &errors) != TG3_OK ||
        !plan) {
        fprintf(stderr, "example: tg3_property_plan_create failed\n");
        tg3_error_stack_free(&errors);
        free(json);
        return 1;
    }
    free(json); /* plan owns its parsed model and decoded curves */

    memset(&frame, 0, sizeof(frame));
    if (tg3_property_frame_init(plan, &frame) != TG3_OK) {
        fprintf(stderr, "example: frame init failed\n");
        tg3_property_plan_free(plan);
        tg3_error_stack_free(&errors);
        return 1;
    }
    if (frame.material_count != 1 || frame.camera_count != 1) {
        fprintf(stderr, "example: expected 1 material and 1 camera, got %u/%u\n",
                frame.material_count, frame.camera_count);
        rc = 1;
        goto cleanup;
    }

    for (i = 0; i < 3; ++i) {
        /* The fixture camera declares aspectRatio=2; the viewport aspect is
         * still supplied (must be finite positive) and would be used for
         * cameras without aspectRatio. Square PPM viewport = 1. */
        if (tg3_property_plan_sample(plan, 0, times[i],
                                    (double)W / (double)H,
                                    &frame, &errors) != TG3_OK) {
            fprintf(stderr, "example: sample t=%.0f failed\n", times[i]);
            rc = 1;
            goto cleanup;
        }
        if (render_frame(&frame, i, times, bbox[i]) != 0) {
            rc = 1;
            goto cleanup;
        }
    }

    /* The f animation changes the projected triangle size/aspect across the
     * three frames; the same fixed triangle must not project identically. */
    if (fabs(bbox[0][2] - bbox[0][0] - (bbox[2][2] - bbox[2][0])) < 1e-6 &&
        fabs(bbox[0][3] - bbox[0][1] - (bbox[2][3] - bbox[2][1])) < 1e-6) {
        fprintf(stderr, "example: projection did not change across frames\n");
        rc = 1;
        goto cleanup;
    }
    /* Color must travel red -> yellow-ish mid -> green via baseColorFactor. */
    if (!(frame.materials[0].base_color_factor[1] > 0.9)) {
        /* Last frame is t=2 green key: g ~ 1, r ~ 0. */
        fprintf(stderr, "example: final frame color not green (g=%f)\n",
                frame.materials[0].base_color_factor[1]);
        rc = 1;
        goto cleanup;
    }
    printf("EXAMPLE property_triangle OK: wrote .task-build/property0.ppm "
           "property1.ppm property2.ppm\n");

cleanup:
    tg3_property_frame_uninit(&frame);
    tg3_property_plan_free(plan);
    tg3_error_stack_free(&errors);
    return rc;
}
