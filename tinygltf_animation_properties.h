/*
 * tinygltf_animation_properties.h - KHR_animation_pointer property plan (v3)
 *
 * Prepared animation property plan on top of the TinyGLTF v3 C loader.
 *
 * The plan parses a self-contained glTF 2.0 JSON document (data-URI embedded
 * buffers only) through the existing tg3_parse() loader at create time,
 * resolves the supported KHR_animation_pointer targets, and decodes the
 * referenced animation curves (STEP / LINEAR / CUBICSPLINE, including
 * componentType + normalized conversion, interleaved byteStride and sparse
 * accessors).
 *
 * Each tg3_property_plan_sample() call starts from the ORIGINAL model
 * material/camera values (the parsed model is never mutated) and produces
 * independent per-material tg3_material_uniforms and per-camera
 * tg3_camera_uniforms (column-major projection matrices) inside the caller's
 * tg3_property_frame. Sampling performs no heap allocation.
 *
 * Supported pointer whitelist (JSON Pointer, RFC 6901 with strict index
 * syntax):
 *   /materials/<i>/pbrMetallicRoughness/baseColorFactor
 *   /materials/<i>/pbrMetallicRoughness/baseColorFactor/<c>   (c = 0..3)
 *   /materials/<i>/pbrMetallicRoughness/metallicFactor
 *   /materials/<i>/pbrMetallicRoughness/roughnessFactor
 *   /cameras/<i>/perspective/yfov
 *   /cameras/<i>/perspective/znear
 *   /cameras/<i>/perspective/zfar
 *   /cameras/<i>/perspective/aspectRatio
 *
 * Ownership:
 *   - tg3_property_plan_create() owns the parsed tg3_model and all plan
 *     data; the caller may release the JSON buffer after it returns.
 *   - tg3_property_frame_init() allocates the frame uniform arrays;
 *     tg3_property_frame_uninit() releases them. A plan must outlive every
 *     frame used with it.
 *   - tg3_property_plan_free() releases the plan and its model.
 *
 * The MIT License (MIT), same terms as tiny_gltf_v3.h.
 */

#ifndef TINYGLTF_ANIMATION_PROPERTIES_H_
#define TINYGLTF_ANIMATION_PROPERTIES_H_

#include "tiny_gltf_v3.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Opaque prepared plan. */
typedef struct tg3_property_plan tg3_property_plan;

/* Per-material animation uniforms produced by a sample. */
typedef struct tg3_material_uniforms {
    double base_color_factor[4]; /* linear RGBA, each in [0, 1] */
    double metallic_factor;      /* [0, 1] */
    double roughness_factor;     /* [0, 1] */
} tg3_material_uniforms;

/* Per-camera animation uniforms. projection is a 4x4 matrix stored in
 * column-major order using the glTF right-handed / OpenGL convention:
 *   m[0] = f/aspect, m[5] = f, m[11] = -1, f = 1/tan(yfov/2);
 * finite zfar:
 *   m[10] = (zfar+znear)/(znear-zfar), m[14] = 2*zfar*znear/(znear-zfar);
 * infinite zfar:
 *   m[10] = -1, m[14] = -2*znear;
 * all other entries are 0. */
typedef struct tg3_camera_uniforms {
    double projection[16];
} tg3_camera_uniforms;

/* A sampled frame. The four documented arrays/counts are filled by
 * tg3_property_plan_sample(); tg3_priv is library-private scratch storage
 * owned by the frame (allocated by frame_init, freed by frame_uninit). */
typedef struct tg3_property_frame {
    tg3_material_uniforms *materials;
    uint32_t                material_count;
    tg3_camera_uniforms    *cameras;
    uint32_t                camera_count;
    void                   *tg3_priv;
} tg3_property_frame;

/* Parse `json` (length `len` bytes of glTF 2.0 JSON; data-URI buffers are
 * decoded by the loader) and build the prepared property plan. `options`
 * may be NULL for defaults. On success *out receives the plan and TG3_OK is
 * returned; on failure *out is set to NULL, the plan (if any) is released
 * and a tg3_error_code is returned; diagnostics are appended to `errors`
 * (may be NULL). The JSON buffer may be freed as soon as the call returns. */
TINYGLTF3_API tg3_error_code tg3_property_plan_create(
    const uint8_t *json, uint64_t len,
    const tg3_parse_options *options,
    tg3_property_plan **out,
    tg3_error_stack *errors);

/* Initialize a frame bound to `plan`: allocates one uniform slot per model
 * material/camera plus private evaluation scratch. The frame struct itself
 * is caller-owned (typically stack storage zero-initialized). */
TINYGLTF3_API tg3_error_code tg3_property_frame_init(
    const tg3_property_plan *plan,
    tg3_property_frame *frame);

/* Sample clip `clip` (the animation index) at time `time` seconds.
 * `viewport_aspect` (finite, > 0) is used for cameras whose perspective
 * omits aspectRatio. The frame is reset to the model baseline and the clip
 * is evaluated from scratch on every call; on any evaluation/validation
 * failure the frame's public uniforms are left unchanged. This function does
 * not allocate heap memory on its success path. */
TINYGLTF3_API tg3_error_code tg3_property_plan_sample(
    const tg3_property_plan *plan,
    uint32_t clip,
    double time,
    double viewport_aspect,
    tg3_property_frame *frame,
    tg3_error_stack *errors);

/* Release all storage owned by a frame and reset its fields. Safe to call
 * on a zero-initialized or already-uninitialized frame. */
TINYGLTF3_API void tg3_property_frame_uninit(tg3_property_frame *frame);

/* Release a plan and its owned parsed model. Safe for NULL. */
TINYGLTF3_API void tg3_property_plan_free(tg3_property_plan *plan);

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* TINYGLTF_ANIMATION_PROPERTIES_H_ */
