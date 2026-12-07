/*
 * tinygltf_animation_properties.c - KHR_animation_pointer property plan
 *
 * Implementation of the API declared in tinygltf_animation_properties.h.
 * Build against tiny_gltf_v3.c (which owns the tg3_parse implementation and
 * the bundled tg3json C parser implementation). This translation unit only
 * references the tg3json_* parser entry points declared by
 * tinygltf_json_c.h (the implementation is compiled into tinygltf.o).
 *
 * See API.md for the contracted behaviour.
 */

#include "tinygltf_animation_properties.h"
#include "tinygltf_json_c.h"

#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

/* ----------------------------------------------------------------------
 * Internal constants and types
 * ---------------------------------------------------------------------- */

#define PA_JSON_DEPTH_LIMIT 512u

enum pa_kind {
    PA_K_MAT_BASE = 0,       /* whole baseColorFactor VEC4 */
    PA_K_MAT_COMP = 1,       /* single baseColorFactor component */
    PA_K_MAT_METALLIC = 2,
    PA_K_MAT_ROUGH = 3,
    PA_K_CAM_YFOV = 4,
    PA_K_CAM_ZNEAR = 5,
    PA_K_CAM_ZFAR = 6,
    PA_K_CAM_ASPECT = 7
};

enum pa_interp {
    PA_INTERP_STEP = 0,
    PA_INTERP_LINEAR = 1,
    PA_INTERP_CUBIC = 2
};

typedef struct pa_curve {
    uint32_t  keys;    /* number of time keyframes K */
    uint32_t  width;   /* target components per key element: 1 or 4 */
    int       interp;  /* pa_interp */
    double   *times;   /* K */
    double   *values;  /* K * width: key values (triplet middle for cubic) */
    double   *tin;     /* K * width: cubic in-tangents (NULL otherwise) */
    double   *tout;    /* K * width: cubic out-tangents (NULL otherwise) */
} pa_curve;

typedef struct pa_binding {
    uint32_t clip;     /* animation index */
    uint32_t channel;  /* channel index inside that animation */
    uint32_t kind;     /* pa_kind */
    uint32_t object;   /* material or camera index */
    uint32_t comp;     /* base color component 0..3 (PA_K_MAT_COMP) */
    pa_curve curve;
} pa_binding;

struct tg3_property_plan {
    tg3_model      model;        /* owned parsed glTF; freed by tg3_model_free */
    uint32_t       clip_count;   /* model.animations_count */
    uint32_t       binding_count;
    pa_binding    *bindings;     /* grouped by clip, then channel order */
    uint32_t      *clip_start;   /* clip_count + 1 offsets into bindings */
    uint8_t       *cam_has_zfar;   /* model.cameras_count */
    uint8_t       *cam_has_aspect; /* model.cameras_count */
};

typedef struct pa_cam_state {
    double  yfov;
    double  znear;
    double  zfar;     /* valid only when has_zfar */
    double  aspect;   /* effective aspect (JSON value or viewport_aspect) */
    uint8_t has_zfar;
    uint8_t has_aspect;
} pa_cam_state;

typedef struct pa_frame_priv {
    const tg3_property_plan *plan;
    tg3_material_uniforms *mat_tmp; /* material_count scratch */
    tg3_camera_uniforms   *cam_tmp; /* camera_count scratch */
    pa_cam_state           *camst;  /* camera_count raw state */
} pa_frame_priv;

typedef struct pa_target {
    uint32_t kind;
    uint32_t object;
    uint32_t comp;
} pa_target;

/* ----------------------------------------------------------------------
 * Small helpers
 * ---------------------------------------------------------------------- */

static int pa_finite(double x) {
    return isfinite(x) != 0;
}

static void pa_push(tg3_error_stack *es, tg3_error_code code, const char *msg) {
    tg3_error_entry *e;
    uint32_t new_cap;
    if (!es) return;
    if (es->count >= es->capacity) {
        new_cap = es->capacity ? es->capacity * 2u : 8u;
        e = (tg3_error_entry *)realloc(es->entries,
                                       (size_t)new_cap * sizeof(tg3_error_entry));
        if (!e) return; /* Drop diagnostic on OOM; return code still reported. */
        es->entries = e;
        es->capacity = new_cap;
    }
    e = &es->entries[es->count++];
    memset(e, 0, sizeof(*e));
    e->severity = TG3_SEVERITY_ERROR;
    e->code = code;
    e->message = msg; /* static string literals have static lifetime */
    e->json_path = NULL;
    e->byte_offset = -1;
    es->has_error = 1;
}

static int pa_streq(const char *a, const char *b) {
    return strcmp(a, b) == 0;
}

/* Canonical RFC 6901 array index: decimal digits only, no leading zero
 * (except the single token "0"), fits uint32. */
static int pa_canonical_index(const char *token, uint32_t *out) {
    size_t len;
    uint64_t v = 0;
    size_t i;
    if (!token) return 0;
    len = strlen(token);
    if (len == 0) return 0;
    if (len > 1 && token[0] == '0') return 0;
    for (i = 0; i < len; ++i) {
        if (token[i] < '0' || token[i] > '9') return 0;
        v = v * 10u + (uint64_t)(token[i] - '0');
        if (v > (uint64_t)UINT32_MAX) return 0;
    }
    *out = (uint32_t)v;
    return 1;
}

/* Split an RFC 6901 JSON Pointer into decoded tokens. Returns 1 on success
 * (ntok may be 0 for the empty root pointer). Malformed escapes return 0. */
static int pa_decode_pointer(const char *s, size_t n, char ***tokens_out,
                             uint32_t *ntok_out) {
    char **tokens;
    uint32_t cap = 1, ntok = 0;
    size_t pos;

    *tokens_out = NULL;
    *ntok_out = 0;
    if (n == 0) return 1; /* "" -> document root */
    if (s[0] != '/') return 0;

    /* Upper bound on segment count. */
    for (pos = 1; pos < n; ++pos) {
        if (s[pos] == '/') ++cap;
    }
    tokens = (char **)calloc(cap, sizeof(char *));
    if (!tokens) return 0;

    pos = 1; /* skip leading '/' */
    while (pos <= n) {
        size_t start = pos;
        size_t j, o = 0;
        char *buf;
        while (pos < n && s[pos] != '/') ++pos;
        buf = (char *)malloc((pos - start) + 1u);
        if (!buf) {
            uint32_t k;
            for (k = 0; k < ntok; ++k) free(tokens[k]);
            free(tokens);
            return 0;
        }
        for (j = start; j < pos; ++j) {
            if (s[j] == '~') {
                if (j + 1 >= pos || (s[j + 1] != '0' && s[j + 1] != '1')) {
                    free(buf);
                    {
                        uint32_t k;
                        for (k = 0; k < ntok; ++k) free(tokens[k]);
                        free(tokens);
                    }
                    return 0;
                }
                buf[o++] = (s[j + 1] == '0') ? '~' : '/';
                ++j;
            } else {
                buf[o++] = s[j];
            }
        }
        buf[o] = '\0';
        tokens[ntok++] = buf;
        if (pos < n) {
            /* s[pos] == '/' */
            ++pos;
        } else {
            break;
        }
    }
    *tokens_out = tokens;
    *ntok_out = ntok;
    return 1;
}

static void pa_free_tokens(char **tokens, uint32_t ntok) {
    uint32_t i;
    if (!tokens) return;
    for (i = 0; i < ntok; ++i) free(tokens[i]);
    free(tokens);
}

/* ----------------------------------------------------------------------
 * Little-endian component decoding with glTF normalized conversion
 * ---------------------------------------------------------------------- */

static uint16_t pa_le16(const uint8_t *p) {
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

static uint32_t pa_le32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static uint64_t pa_le64(const uint8_t *p) {
    uint64_t v = 0;
    int i;
    for (i = 0; i < 8; ++i) v |= (uint64_t)p[i] << (8 * i);
    return v;
}

/* Decode one accessor component at p. Applies componentType and normalized
 * conversion per glTF 2.0. Returns NaN-style impossible value via 0 on
 * unknown component type (callers validate component types first). */
static double pa_decode_component(const uint8_t *p, int32_t component_type,
                                  int32_t normalized) {
    switch (component_type) {
        case TG3_COMPONENT_TYPE_BYTE: {
            int8_t v;
            memcpy(&v, p, 1);
            return normalized ? (double)v / 127.0 : (double)v;
        }
        case TG3_COMPONENT_TYPE_UNSIGNED_BYTE: {
            uint8_t v = p[0];
            return normalized ? (double)v / 255.0 : (double)v;
        }
        case TG3_COMPONENT_TYPE_SHORT: {
            int16_t v;
            uint16_t bits = pa_le16(p);
            memcpy(&v, &bits, 2);
            return normalized ? (double)v / 32767.0 : (double)v;
        }
        case TG3_COMPONENT_TYPE_UNSIGNED_SHORT: {
            uint16_t v = pa_le16(p);
            return normalized ? (double)v / 65535.0 : (double)v;
        }
        case TG3_COMPONENT_TYPE_INT: {
            int32_t v;
            uint32_t bits = pa_le32(p);
            memcpy(&v, &bits, 4);
            return normalized ? (double)v / 2147483647.0 : (double)v;
        }
        case TG3_COMPONENT_TYPE_UNSIGNED_INT: {
            uint32_t v = pa_le32(p);
            return normalized ? (double)v / 4294967295.0 : (double)v;
        }
        case TG3_COMPONENT_TYPE_FLOAT: {
            float f;
            uint32_t bits = pa_le32(p);
            memcpy(&f, &bits, 4);
            return (double)f;
        }
        case TG3_COMPONENT_TYPE_DOUBLE: {
            double d;
            uint64_t bits = pa_le64(p);
            memcpy(&d, &bits, 8);
            return d;
        }
        default:
            return 0.0;
    }
}

static uint64_t pa_decode_index(const uint8_t *p, int32_t component_type) {
    switch (component_type) {
        case TG3_COMPONENT_TYPE_UNSIGNED_BYTE:  return (uint64_t)p[0];
        case TG3_COMPONENT_TYPE_UNSIGNED_SHORT: return (uint64_t)pa_le16(p);
        case TG3_COMPONENT_TYPE_UNSIGNED_INT:  return (uint64_t)pa_le32(p);
        default: return UINT64_MAX;
    }
}

/* Check [off, off+len) is within a loaded buffer data span. */
static int pa_range_ok(uint64_t off, uint64_t len, uint64_t data_count) {
    if (len > data_count) return 0;
    return off <= data_count - len;
}

/* Read `count` accessor elements, each `nc` components, with an explicit
 * stride (0 must already have been resolved to the tightly packed size by
 * the caller). Writes count*nc doubles. Performs all bounds checks. */
static int pa_read_elements(const uint8_t *data, uint64_t data_count,
                            uint64_t base_offset, uint32_t stride,
                            int32_t component_type, int32_t normalized,
                            uint32_t nc, uint64_t count, double *out) {
    int32_t cs = tg3_component_size(component_type);
    uint64_t packed;
    uint64_t k;
    uint32_t c;
    if (cs <= 0 || nc == 0) return 0;
    packed = (uint64_t)cs * (uint64_t)nc;
    if ((uint64_t)stride < packed) return 0;
    for (k = 0; k < count; ++k) {
        uint64_t row = base_offset + k * (uint64_t)stride;
        for (c = 0; c < nc; ++c) {
            uint64_t off = row + (uint64_t)c * (uint64_t)cs;
            if (!pa_range_ok(off, (uint64_t)cs, data_count)) return 0;
            out[(size_t)(k * (uint64_t)nc + c)] =
                pa_decode_component(data + off, component_type, normalized);
        }
    }
    return 1;
}

/* Read a full accessor (count * num_components doubles) including sparse
 * override application and the no-bufferView all-zero base case. */
static int pa_read_accessor(const tg3_model *m, const tg3_accessor *acc,
                            double *out, size_t out_capacity) {
    int32_t nc32 = tg3_num_components(acc->type);
    uint64_t total;
    uint64_t i;
    if (nc32 <= 0) return 0;
    if (acc->count == 0) return 0;
    if (acc->count > UINT64_MAX / (uint64_t)nc32) return 0;
    total = acc->count * (uint64_t)nc32;
    if ((uint64_t)out_capacity < total) return 0;
    memset(out, 0, (size_t)total * sizeof(double));

    if (acc->buffer_view >= 0) {
        const tg3_buffer_view *bv;
        const tg3_buffer *buf;
        uint32_t nc = (uint32_t)nc32;
        uint32_t cs;
        uint32_t stride;
        if ((uint32_t)acc->buffer_view >= m->buffer_views_count) return 0;
        bv = &m->buffer_views[acc->buffer_view];
        if (bv->buffer < 0 || (uint32_t)bv->buffer >= m->buffers_count) return 0;
        buf = &m->buffers[bv->buffer];
        cs = (uint32_t)tg3_component_size(acc->component_type);
        if (cs == 0) return 0;
        stride = bv->byte_stride ? bv->byte_stride : cs * nc;
        if (!pa_read_elements(buf->data.data, buf->data.count,
                              bv->byte_offset + acc->byte_offset, stride,
                              acc->component_type, acc->normalized, nc,
                              acc->count, out)) {
            return 0;
        }
    }

    if (acc->sparse.is_sparse) {
        int32_t sc = acc->sparse.count;
        uint64_t sparse_count;
        uint64_t *indices = NULL;
        if (sc < 0 || (uint64_t)sc > acc->count) return 0;
        sparse_count = (uint64_t)sc;
        if (sparse_count == 0) return 1;

        /* Sparse indices. */
        {
            const tg3_accessor_sparse_indices *si = &acc->sparse.indices;
            const tg3_buffer_view *ibv;
            const tg3_buffer *ibuf;
            int32_t ics32 = tg3_component_size(si->component_type);
            uint32_t ics, istride;
            if (ics32 <= 0 ||
                (si->component_type != TG3_COMPONENT_TYPE_UNSIGNED_BYTE &&
                 si->component_type != TG3_COMPONENT_TYPE_UNSIGNED_SHORT &&
                 si->component_type != TG3_COMPONENT_TYPE_UNSIGNED_INT)) {
                return 0;
            }
            ics = (uint32_t)ics32;
            if (si->buffer_view < 0 ||
                (uint32_t)si->buffer_view >= m->buffer_views_count) {
                return 0;
            }
            ibv = &m->buffer_views[si->buffer_view];
            if (ibv->buffer < 0 || (uint32_t)ibv->buffer >= m->buffers_count) {
                return 0;
            }
            ibuf = &m->buffers[ibv->buffer];
            istride = ibv->byte_stride ? ibv->byte_stride : ics;
            indices = (uint64_t *)malloc((size_t)sparse_count * sizeof(uint64_t));
            if (!indices) return 0;
            for (i = 0; i < sparse_count; ++i) {
                uint64_t off = ibv->byte_offset + si->byte_offset +
                               i * (uint64_t)istride;
                uint64_t idx;
                if (!pa_range_ok(off, (uint64_t)ics, ibuf->data.count)) {
                    free(indices);
                    return 0;
                }
                idx = pa_decode_index(ibuf->data.data + off, si->component_type);
                if (idx == UINT64_MAX || idx >= acc->count) {
                    free(indices);
                    return 0; /* sparse index out of range */
                }
                indices[i] = idx;
            }
        }

        /* Sparse values override the base (zero or dense) accessor data. */
        {
            const tg3_accessor_sparse_values *sv = &acc->sparse.values;
            const tg3_buffer_view *vbv;
            const tg3_buffer *vbuf;
            uint32_t nc = (uint32_t)nc32;
            int32_t cs32 = tg3_component_size(acc->component_type);
            uint32_t cs, vstride;
            double *tmp;
            if (cs32 <= 0 || sv->buffer_view < 0 ||
                (uint32_t)sv->buffer_view >= m->buffer_views_count) {
                free(indices);
                return 0;
            }
            vbv = &m->buffer_views[sv->buffer_view];
            if (vbv->buffer < 0 || (uint32_t)vbv->buffer >= m->buffers_count) {
                free(indices);
                return 0;
            }
            vbuf = &m->buffers[vbv->buffer];
            cs = (uint32_t)cs32;
            vstride = vbv->byte_stride ? vbv->byte_stride : cs * nc;
            tmp = (double *)malloc((size_t)sparse_count * (size_t)nc * sizeof(double));
            if (!tmp) {
                free(indices);
                return 0;
            }
            if (!pa_read_elements(vbuf->data.data, vbuf->data.count,
                                  vbv->byte_offset + sv->byte_offset, vstride,
                                  acc->component_type, acc->normalized, nc,
                                  sparse_count, tmp)) {
                free(tmp);
                free(indices);
                return 0;
            }
            for (i = 0; i < sparse_count; ++i) {
                uint64_t dst = indices[i] * (uint64_t)nc;
                uint32_t c;
                for (c = 0; c < nc; ++c) {
                    out[(size_t)dst + c] = tmp[(size_t)i * nc + c];
                }
            }
            free(tmp);
        }
        free(indices);
    }
    return 1;
}

/* ----------------------------------------------------------------------
 * Curve construction (create-time decode and validation)
 * ---------------------------------------------------------------------- */

static void pa_curve_free(pa_curve *c) {
    if (!c) return;
    free(c->times);
    free(c->values);
    free(c->tin);
    free(c->tout);
    memset(c, 0, sizeof(*c));
}

static tg3_error_code pa_build_curve(const tg3_model *m,
                                     const tg3_animation_sampler *samp,
                                     int interp, uint32_t width,
                                     pa_curve *curve, tg3_error_stack *es) {
    const tg3_accessor *in_acc;
    const tg3_accessor *out_acc;
    uint32_t K;
    int32_t out_nc;
    uint64_t expected_elements;
    double *time_raw = NULL;
    double *out_raw = NULL;
    uint64_t out_total;
    uint32_t k, c;
    tg3_error_code rc = TG3_ERR_INVALID_ACCESSOR;

    memset(curve, 0, sizeof(*curve));    if (samp->input < 0 || (uint32_t)samp->input >= m->accessors_count ||
        samp->output < 0 || (uint32_t)samp->output >= m->accessors_count) {
        pa_push(es, TG3_ERR_INVALID_INDEX,
                "animation sampler input/output accessor index out of range");
        return TG3_ERR_INVALID_INDEX;
    }
    in_acc = &m->accessors[samp->input];
    out_acc = &m->accessors[samp->output];

    if (in_acc->type != TG3_TYPE_SCALAR) {
        pa_push(es, TG3_ERR_INVALID_ACCESSOR,
                "animation time (sampler.input) accessor must be SCALAR");
        return TG3_ERR_INVALID_ACCESSOR;
    }
    if (in_acc->count < 1) {
        pa_push(es, TG3_ERR_INVALID_ACCESSOR,
                "animation time accessor must contain at least one keyframe");
        return TG3_ERR_INVALID_ACCESSOR;
    }
    K = (uint32_t)in_acc->count; /* practical bound: parser range checks */

    out_nc = tg3_num_components(out_acc->type);
    if (out_nc <= 0 || (uint32_t)out_nc != width) {
        pa_push(es, TG3_ERR_INVALID_ACCESSOR,
                "animation output accessor component count does not match target width");
        return TG3_ERR_INVALID_ACCESSOR;
    }
    expected_elements = (interp == PA_INTERP_CUBIC) ? 3u * (uint64_t)K : (uint64_t)K;
    if (out_acc->count != expected_elements) {
        pa_push(es, TG3_ERR_INVALID_ACCESSOR,
                "animation output accessor count does not match keyframe count "
                "(CUBICSPLINE requires 3 output elements per key)");
        return TG3_ERR_INVALID_ACCESSOR;
    }
    if (out_acc->count > UINT64_MAX / (uint64_t)width) {
        pa_push(es, TG3_ERR_OUT_OF_MEMORY, "curve data size overflows");
        return TG3_ERR_OUT_OF_MEMORY;
    }
    out_total = out_acc->count * (uint64_t)width;
    if (out_total > (uint64_t)SIZE_MAX / sizeof(double)) {
        pa_push(es, TG3_ERR_OUT_OF_MEMORY, "curve data too large");
        return TG3_ERR_OUT_OF_MEMORY;
    }

    time_raw = (double *)malloc((size_t)K * sizeof(double));
    out_raw = (double *)malloc((size_t)out_total * sizeof(double));
    if (!time_raw || !out_raw) {
        free(time_raw);
        free(out_raw);
        pa_push(es, TG3_ERR_OUT_OF_MEMORY, "out of memory decoding animation curve");
        return TG3_ERR_OUT_OF_MEMORY;
    }

    if (!pa_read_accessor(m, in_acc, time_raw, K)) {
        pa_push(es, TG3_ERR_INVALID_ACCESSOR,
                "failed to read animation time accessor (range/stride/component)");
        goto fail;
    }
    for (k = 0; k < K; ++k) {
        if (!pa_finite(time_raw[k])) {
            pa_push(es, TG3_ERR_INVALID_ACCESSOR,
                    "animation time contains a non-finite value");
            goto fail;
        }
        if (k > 0 && !(time_raw[k] > time_raw[k - 1])) {
            pa_push(es, TG3_ERR_INVALID_ACCESSOR,
                    "animation time keys must be strictly increasing");
            goto fail;
        }
    }

    if (!pa_read_accessor(m, out_acc, out_raw, (size_t)out_total)) {
        pa_push(es, TG3_ERR_INVALID_ACCESSOR,
                "failed to read animation output accessor (range/stride/sparse/component)");
        goto fail;
    }
    for (k = 0; k < (uint32_t)out_total; ++k) {
        if (!pa_finite(out_raw[k])) {
            pa_push(es, TG3_ERR_INVALID_ACCESSOR,
                    "animation output curve contains a non-finite value");
            goto fail;
        }
    }

    curve->keys = K;
    curve->width = width;
    curve->interp = interp;
    curve->times = time_raw;
    time_raw = NULL;
    curve->values = (double *)malloc((size_t)K * width * sizeof(double));
    if (!curve->values) {
        pa_push(es, TG3_ERR_OUT_OF_MEMORY, "out of memory preparing curve values");
        rc = TG3_ERR_OUT_OF_MEMORY;
        goto fail;
    }

    if (interp == PA_INTERP_CUBIC) {
        curve->tin = (double *)malloc((size_t)K * width * sizeof(double));
        curve->tout = (double *)malloc((size_t)K * width * sizeof(double));
        if (!curve->tin || !curve->tout) {
            pa_push(es, TG3_ERR_OUT_OF_MEMORY, "out of memory preparing cubic tangents");
            rc = TG3_ERR_OUT_OF_MEMORY;
            goto fail;
        }
        for (k = 0; k < K; ++k) {
            for (c = 0; c < width; ++c) {
                curve->tin[(size_t)k * width + c] =
                    out_raw[(size_t)(3u * k + 0u) * width + c];
                curve->values[(size_t)k * width + c] =
                    out_raw[(size_t)(3u * k + 1u) * width + c];
                curve->tout[(size_t)k * width + c] =
                    out_raw[(size_t)(3u * k + 2u) * width + c];
            }
        }
    } else {
        for (k = 0; k < K; ++k) {
            for (c = 0; c < width; ++c) {
                curve->values[(size_t)k * width + c] =
                    out_raw[(size_t)k * width + c];
            }
        }
    }

    free(out_raw);
    return TG3_OK;

fail:
    free(time_raw);
    free(out_raw);
    pa_curve_free(curve);
    return rc;
}

/* ----------------------------------------------------------------------
 * Pointer target classification against the raw glTF JSON document
 *
 * The raw document is used (in addition to the parsed tg3_model) so that
 * object-existence and schema-default rules are exact: zfar and
 * aspectRatio have no numeric default and a pointer at an absent property
 * is rejected; material factors carry glTF defaults supplied by the
 * parser into the model baseline.
 * ---------------------------------------------------------------------- */

static const tg3json_value *pa_doc_elem(const tg3json_value *root,
                                        const char *array_key, uint32_t idx) {
    const tg3json_value *arr = tg3json_object_get(root, array_key);
    const tg3json_value *el;
    if (!arr || arr->type != TG3JSON_ARRAY) return NULL;
    if ((size_t)idx >= arr->u.array.count) return NULL;
    el = tg3json_array_get(arr, (size_t)idx);
    return el;
}

static int pa_json_number(const tg3json_value *v) {
    return v && (v->type == TG3JSON_INT || v->type == TG3JSON_REAL);
}

static tg3_error_code pa_classify_target(const tg3_property_plan *p,
                                        const tg3json_value *doc,
                                        char **toks, uint32_t ntok,
                                        tg3_error_stack *es,
                                        pa_target *tgt) {
    uint32_t idx;

    memset(tgt, 0, sizeof(*tgt));

    /* /materials/<i>/pbrMetallicRoughness/baseColorFactor/<c> */
    if (ntok == 5 && pa_streq(toks[0], "materials") &&
        pa_streq(toks[2], "pbrMetallicRoughness") &&
        pa_streq(toks[3], "baseColorFactor")) {
        const tg3json_value *mat;
        const tg3json_value *pbr;
        const tg3json_value *bc;
        if (!pa_canonical_index(toks[1], &idx) || idx >= p->model.materials_count) {
            pa_push(es, TG3_ERR_INVALID_INDEX,
                    "KHR_animation_pointer material index is invalid or has a leading zero");
            return TG3_ERR_INVALID_INDEX;
        }
        tgt->object = idx;
        if (!pa_canonical_index(toks[4], &tgt->comp) || tgt->comp > 3u) {
            pa_push(es, TG3_ERR_INVALID_INDEX,
                    "baseColorFactor component index must be a canonical index in 0..3");
            return TG3_ERR_INVALID_INDEX;
        }
        tgt->kind = PA_K_MAT_COMP;
        mat = pa_doc_elem(doc, "materials", tgt->object);
        if (!mat || mat->type != TG3JSON_OBJECT) {
            pa_push(es, TG3_ERR_INVALID_INDEX, "target material object is missing");
            return TG3_ERR_INVALID_INDEX;
        }
        pbr = tg3json_object_get(mat, "pbrMetallicRoughness");
        if (pbr && pbr->type == TG3JSON_OBJECT) {
            bc = tg3json_object_get(pbr, "baseColorFactor");
            if (bc) {
                const tg3json_value *el;
                if (bc->type != TG3JSON_ARRAY) {
                    pa_push(es, TG3_ERR_INVALID_VALUE,
                            "baseColorFactor must be a JSON array");
                    return TG3_ERR_INVALID_VALUE;
                }
                if (tgt->comp >= bc->u.array.count) {
                    pa_push(es, TG3_ERR_INVALID_INDEX,
                            "baseColorFactor component index is out of range");
                    return TG3_ERR_INVALID_INDEX;
                }
                el = tg3json_array_get(bc, tgt->comp);
                if (!pa_json_number(el)) {
                    pa_push(es, TG3_ERR_INVALID_VALUE,
                            "baseColorFactor component must be a number");
                    return TG3_ERR_INVALID_VALUE;
                }
            }
            /* Absent baseColorFactor uses the glTF default [1,1,1,1], so the
             * component target is defined by the schema default. */
        }
        return TG3_OK;
    }

    /* /materials/<i>/pbrMetallicRoughness/<leaf> */
    if (ntok == 4 && pa_streq(toks[0], "materials") &&
        pa_streq(toks[2], "pbrMetallicRoughness")) {
        const tg3json_value *mat;
        const tg3json_value *pbr;
        const tg3json_value *leafv;
        if (!pa_canonical_index(toks[1], &idx) || idx >= p->model.materials_count) {
            pa_push(es, TG3_ERR_INVALID_INDEX,
                    "KHR_animation_pointer material index is invalid or has a leading zero");
            return TG3_ERR_INVALID_INDEX;
        }
        tgt->object = idx;
        if (pa_streq(toks[3], "baseColorFactor")) {
            tgt->kind = PA_K_MAT_BASE;
        } else if (pa_streq(toks[3], "metallicFactor")) {
            tgt->kind = PA_K_MAT_METALLIC;
        } else if (pa_streq(toks[3], "roughnessFactor")) {
            tgt->kind = PA_K_MAT_ROUGH;
        } else {
            pa_push(es, TG3_ERR_INVALID_VALUE,
                    "Unsupported KHR_animation_pointer material target");
            return TG3_ERR_INVALID_VALUE;
        }
        mat = pa_doc_elem(doc, "materials", tgt->object);
        if (!mat || mat->type != TG3JSON_OBJECT) {
            pa_push(es, TG3_ERR_INVALID_INDEX, "target material object is missing");
            return TG3_ERR_INVALID_INDEX;
        }
        pbr = tg3json_object_get(mat, "pbrMetallicRoughness");
        if (pbr && pbr->type == TG3JSON_OBJECT) {
            leafv = tg3json_object_get(pbr, toks[3]);
            if (leafv) {
                if (tgt->kind == PA_K_MAT_BASE) {
                    if (leafv->type != TG3JSON_ARRAY || leafv->u.array.count != 4) {
                        pa_push(es, TG3_ERR_INVALID_VALUE,
                                "baseColorFactor must be a 4-component array");
                        return TG3_ERR_INVALID_VALUE;
                    }
                    {
                        uint32_t c;
                        for (c = 0; c < 4; ++c) {
                            if (!pa_json_number(tg3json_array_get(leafv, c))) {
                                pa_push(es, TG3_ERR_INVALID_VALUE,
                                        "baseColorFactor components must be numbers");
                                return TG3_ERR_INVALID_VALUE;
                            }
                        }
                    }
                } else if (!pa_json_number(leafv)) {
                    pa_push(es, TG3_ERR_INVALID_VALUE,
                            "material factor target must be a number");
                    return TG3_ERR_INVALID_VALUE;
                }
            }
            /* Absent metallicFactor/roughnessFactor/baseColorFactor take the
             * glTF schema defaults, which the parser has already applied to
             * the model baseline. */
        }
        return TG3_OK;
    }

    /* /cameras/<i>/perspective/<leaf> */
    if (ntok == 4 && pa_streq(toks[0], "cameras") &&
        pa_streq(toks[2], "perspective")) {
        const tg3json_value *cam;
        const tg3json_value *typev;
        const tg3json_value *persp;
        const tg3json_value *leafv;
        const char *leaf_name;
        if (!pa_canonical_index(toks[1], &idx) || idx >= p->model.cameras_count) {
            pa_push(es, TG3_ERR_INVALID_INDEX,
                    "KHR_animation_pointer camera index is invalid or has a leading zero");
            return TG3_ERR_INVALID_INDEX;
        }
        tgt->object = idx;
        leaf_name = toks[3];
        if (pa_streq(leaf_name, "yfov")) {
            tgt->kind = PA_K_CAM_YFOV;
        } else if (pa_streq(leaf_name, "znear")) {
            tgt->kind = PA_K_CAM_ZNEAR;
        } else if (pa_streq(leaf_name, "zfar")) {
            tgt->kind = PA_K_CAM_ZFAR;
        } else if (pa_streq(leaf_name, "aspectRatio")) {
            tgt->kind = PA_K_CAM_ASPECT;
        } else {
            pa_push(es, TG3_ERR_INVALID_VALUE,
                    "Unsupported KHR_animation_pointer camera target");
            return TG3_ERR_INVALID_VALUE;
        }
        cam = pa_doc_elem(doc, "cameras", tgt->object);
        if (!cam || cam->type != TG3JSON_OBJECT) {
            pa_push(es, TG3_ERR_INVALID_INDEX, "target camera object is missing");
            return TG3_ERR_INVALID_INDEX;
        }
        typev = tg3json_object_get(cam, "type");
        if (!typev || typev->type != TG3JSON_STRING ||
            strcmp(typev->u.string.ptr, "perspective") != 0) {
            pa_push(es, TG3_ERR_INVALID_VALUE,
                    "Camera pointer target requires a perspective camera");
            return TG3_ERR_INVALID_VALUE;
        }
        persp = tg3json_object_get(cam, "perspective");
        if (!persp || persp->type != TG3JSON_OBJECT) {
            pa_push(es, TG3_ERR_INVALID_VALUE,
                    "Camera perspective object is missing");
            return TG3_ERR_INVALID_VALUE;
        }
        leafv = tg3json_object_get(persp, leaf_name);
        /* yfov/znear are required; zfar/aspectRatio have no numeric default.
         * In every case the property must literally exist in the JSON. */
        if (!pa_json_number(leafv)) {
            pa_push(es, TG3_ERR_INVALID_VALUE,
                    "Camera pointer target property is not defined in the glTF JSON "
                    "(zfar/aspectRatio have no default that may be synthesized)");
            return TG3_ERR_INVALID_VALUE;
        }
        return TG3_OK;
    }

    pa_push(es, TG3_ERR_INVALID_VALUE,
            "KHR_animation_pointer is not in the supported material/camera whitelist");
    return TG3_ERR_INVALID_VALUE;
}

static uint32_t pa_kind_width(uint32_t kind) {
    return (kind == PA_K_MAT_BASE) ? 4u : 1u;
}

/* Two bindings conflict inside one clip when they name the same property
 * or when the whole baseColorFactor overlaps one of its components. */
static int pa_bindings_conflict(const pa_binding *a, const pa_binding *b) {
    if (a->kind == b->kind && a->object == b->object && a->comp == b->comp) {
        return 1;
    }
    if (a->object == b->object) {
        if (a->kind == PA_K_MAT_BASE && b->kind == PA_K_MAT_COMP) return 1;
        if (b->kind == PA_K_MAT_BASE && a->kind == PA_K_MAT_COMP) return 1;
    }
    return 0;
}

/* ----------------------------------------------------------------------
 * Plan construction
 * ---------------------------------------------------------------------- */

static void pa_plan_release(struct tg3_property_plan *p) {
    uint32_t i;
    if (!p) return;
    if (p->bindings) {
        for (i = 0; i < p->binding_count; ++i) pa_curve_free(&p->bindings[i].curve);
        free(p->bindings);
    }
    free(p->clip_start);
    free(p->cam_has_zfar);
    free(p->cam_has_aspect);
    tg3_model_free(&p->model);
    memset(p, 0, sizeof(*p));
}

static tg3_error_code pa_build_plan(tg3_property_plan *p,
                                   const tg3json_value *doc,
                                   tg3_error_stack *es) {
    pa_binding *items = NULL;
    uint32_t count = 0, cap = 0;
    uint32_t *clip_counts = NULL;
    uint32_t a, ch, i, j;
    tg3_error_code rc = TG3_OK;

    p->clip_count = p->model.animations_count;

    p->cam_has_zfar = (uint8_t *)calloc(p->model.cameras_count ? p->model.cameras_count : 1u, 1);
    p->cam_has_aspect = (uint8_t *)calloc(p->model.cameras_count ? p->model.cameras_count : 1u, 1);
    clip_counts = (uint32_t *)calloc(p->clip_count ? p->clip_count : 1u, sizeof(uint32_t));
    if ((p->model.cameras_count && (!p->cam_has_zfar || !p->cam_has_aspect)) ||
        (p->clip_count && !clip_counts)) {
        pa_push(es, TG3_ERR_OUT_OF_MEMORY, "out of memory building property plan");
        rc = TG3_ERR_OUT_OF_MEMORY;
        goto done;
    }

    /* Presence tables for optional camera properties (raw JSON authority). */
    for (a = 0; a < p->model.cameras_count; ++a) {
        const tg3json_value *cam = pa_doc_elem(doc, "cameras", a);
        const tg3json_value *persp = cam ? tg3json_object_get(cam, "perspective") : NULL;
        if (persp && persp->type == TG3JSON_OBJECT) {
            if (tg3json_object_get(persp, "zfar")) p->cam_has_zfar[a] = 1;
            if (tg3json_object_get(persp, "aspectRatio")) p->cam_has_aspect[a] = 1;
        }
    }

    for (a = 0; a < p->model.animations_count; ++a) {
        const tg3_animation *anim = &p->model.animations[a];
        const tg3json_value *animj = pa_doc_elem(doc, "animations", a);
        const tg3json_value *chansj = animj ? tg3json_object_get(animj, "channels") : NULL;

        for (ch = 0; ch < anim->channels_count; ++ch) {
            const tg3_animation_channel *chan = &anim->channels[ch];
            const tg3json_value *chj = chansj && chansj->type == TG3JSON_ARRAY
                ? tg3json_array_get(chansj, ch) : NULL;
            const tg3json_value *tgtj = chj ? tg3json_object_get(chj, "target") : NULL;
            const tg3json_value *extj = tgtj ? tg3json_object_get(tgtj, "extensions") : NULL;
            const tg3json_value *khr = extj ? tg3json_object_get(extj, "KHR_animation_pointer") : NULL;
            char **toks = NULL;
            uint32_t ntok = 0;
            pa_target tgt;
            const tg3json_value *pv;
            const tg3_animation_sampler *samp;
            int interp;
            pa_binding b;

            if (!khr) {
                /* Ordinary node/morph channel: out of scope for this plan.
                 * But path "pointer" without the extension is invalid. */
                if (chan->target.path.data &&
                    tg3_str_equals_cstr(chan->target.path, "pointer")) {
                    pa_push(es, TG3_ERR_INVALID_ANIMATION,
                            "channel target.path \"pointer\" requires the KHR_animation_pointer extension");
                    rc = TG3_ERR_INVALID_ANIMATION;
                    goto done;
                }
                continue;
            }

            if (!tg3_str_equals_cstr(chan->target.path, "pointer")) {
                pa_push(es, TG3_ERR_INVALID_ANIMATION,
                        "KHR_animation_pointer requires target.path to be \"pointer\"");
                rc = TG3_ERR_INVALID_ANIMATION;
                goto done;
            }
            if (chan->target.node != -1) {
                pa_push(es, TG3_ERR_INVALID_ANIMATION,
                        "KHR_animation_pointer target must not specify a node");
                rc = TG3_ERR_INVALID_ANIMATION;
                goto done;
            }
            pv = tg3json_object_get(khr, "pointer");
            if (!pv || pv->type != TG3JSON_STRING) {
                pa_push(es, TG3_ERR_INVALID_VALUE,
                        "KHR_animation_pointer extension requires a string \"pointer\"");
                rc = TG3_ERR_INVALID_VALUE;
                goto done;
            }
            if (!pa_decode_pointer(pv->u.string.ptr, pv->u.string.len, &toks, &ntok)) {
                pa_push(es, TG3_ERR_INVALID_VALUE,
                        "KHR_animation_pointer \"pointer\" is not a valid RFC 6901 JSON Pointer");
                rc = TG3_ERR_INVALID_VALUE;
                goto done;
            }
            rc = pa_classify_target(p, doc, toks, ntok, es, &tgt);
            pa_free_tokens(toks, ntok);
            if (rc != TG3_OK) goto done;

            if (chan->sampler < 0 || (uint32_t)chan->sampler >= anim->samplers_count) {
                pa_push(es, TG3_ERR_INVALID_ANIMATION,
                        "animation channel sampler index is out of range");
                rc = TG3_ERR_INVALID_ANIMATION;
                goto done;
            }
            samp = &anim->samplers[chan->sampler];
            if (tg3_str_equals_cstr(samp->interpolation, "STEP")) {
                interp = PA_INTERP_STEP;
            } else if (tg3_str_equals_cstr(samp->interpolation, "LINEAR")) {
                interp = PA_INTERP_LINEAR;
            } else if (tg3_str_equals_cstr(samp->interpolation, "CUBICSPLINE")) {
                interp = PA_INTERP_CUBIC;
            } else {
                pa_push(es, TG3_ERR_INVALID_ANIMATION,
                        "Unsupported animation interpolation (only STEP, LINEAR, CUBICSPLINE)");
                rc = TG3_ERR_INVALID_ANIMATION;
                goto done;
            }

            memset(&b, 0, sizeof(b));
            b.clip = a;
            b.channel = ch;
            b.kind = tgt.kind;
            b.object = tgt.object;
            b.comp = tgt.comp;
            rc = pa_build_curve(&p->model, samp, interp, pa_kind_width(tgt.kind),
                                &b.curve, es);
            if (rc != TG3_OK) {
                pa_curve_free(&b.curve);
                goto done;
            }

            if (count == cap) {
                uint32_t new_cap = cap ? cap * 2u : 16u;
                pa_binding *ni = (pa_binding *)realloc(items,
                                                       (size_t)new_cap * sizeof(pa_binding));
                if (!ni) {
                    pa_curve_free(&b.curve);
                    pa_push(es, TG3_ERR_OUT_OF_MEMORY, "out of memory storing property binding");
                    rc = TG3_ERR_OUT_OF_MEMORY;
                    goto done;
                }
                items = ni;
                cap = new_cap;
            }
            items[count++] = b;
            ++clip_counts[a];
        }
    }

    /* Reject duplicate properties and whole/part overlaps within one clip.
     * Different clips may share targets. */
    for (i = 0; i < count; ++i) {
        for (j = i + 1; j < count; ++j) {
            if (items[i].clip == items[j].clip &&
                pa_bindings_conflict(&items[i], &items[j])) {
                pa_push(es, TG3_ERR_INVALID_ANIMATION,
                        "Duplicate or overlapping KHR_animation_pointer target within one clip "
                        "(repeated property or whole baseColorFactor plus a component)");
                rc = TG3_ERR_INVALID_ANIMATION;
                goto done;
            }
        }
    }

    p->bindings = items;
    p->binding_count = count;
    items = NULL; /* ownership transferred */
    p->clip_start = (uint32_t *)calloc((size_t)p->clip_count + 1u, sizeof(uint32_t));
    if (!p->clip_start) {
        pa_push(es, TG3_ERR_OUT_OF_MEMORY, "out of memory building clip index");
        rc = TG3_ERR_OUT_OF_MEMORY;
        goto done;
    }
    {
        uint32_t off = 0;
        for (a = 0; a < p->clip_count; ++a) {
            p->clip_start[a] = off;
            off += clip_counts[a];
        }
        p->clip_start[p->clip_count] = off;
    }

done:
    free(clip_counts);
    if (rc != TG3_OK) {
        uint32_t k2;
        for (k2 = 0; k2 < count; ++k2) pa_curve_free(&items[k2].curve);
        free(items);
    }
    return rc;
}

/* ----------------------------------------------------------------------
 * Public: create / free
 * ---------------------------------------------------------------------- */

TINYGLTF3_API tg3_error_code tg3_property_plan_create(
    const uint8_t *json, uint64_t len,
    const tg3_parse_options *options,
    tg3_property_plan **out,
    tg3_error_stack *errors) {
    tg3_property_plan *plan;
    tg3_error_code rc;
    tg3json_value doc;
    tg3json_parse_options json_opts;
    const char *error_pos = NULL;

    if (!out) {
        pa_push(errors, TG3_ERR_INVALID_VALUE, "tg3_property_plan_create: out is NULL");
        return TG3_ERR_INVALID_VALUE;
    }
    *out = NULL;
    if (!json || len == 0) {
        pa_push(errors, TG3_ERR_JSON_PARSE, "tg3_property_plan_create: empty JSON input");
        return TG3_ERR_JSON_PARSE;
    }

    plan = (tg3_property_plan *)calloc(1, sizeof(*plan));
    if (!plan) {
        pa_push(errors, TG3_ERR_OUT_OF_MEMORY, "out of memory allocating property plan");
        return TG3_ERR_OUT_OF_MEMORY;
    }

    /* The existing parser owns model loading, data-URI buffer decoding,
     * index/range validation and default values. */
    rc = tg3_parse(&plan->model, errors, json, len, NULL, 0, options);
    if (rc != TG3_OK) {
        pa_plan_release(plan);
        free(plan);
        return rc;
    }

    /* Second parse with the same bundled JSON parser for exact pointer and
     * object-existence resolution. Create-time only; the document is freed
     * before this function returns and the caller may free `json`. */
    memset(&doc, 0, sizeof(doc));
    memset(&json_opts, 0, sizeof(json_opts));
    json_opts.depth_limit = PA_JSON_DEPTH_LIMIT;
    json_opts.max_string_length = TINYGLTF3_MAX_STRING_LENGTH;
    if (options) {
        json_opts.memory_budget = options->memory.memory_budget;
        json_opts.max_single_alloc = options->memory.max_single_alloc;
        json_opts.parse_float32 = options->parse_float32;
    }
    if (!tg3json_parse_n_opts((const char *)json, (size_t)len, &json_opts,
                              &doc, &error_pos) || doc.type != TG3JSON_OBJECT) {
        pa_push(errors, TG3_ERR_JSON_PARSE,
                "property plan: failed to re-parse glTF JSON for pointer resolution");
        tg3json_value_free(&doc);
        pa_plan_release(plan);
        free(plan);
        return TG3_ERR_JSON_PARSE;
    }

    rc = pa_build_plan(plan, &doc, errors);
    tg3json_value_free(&doc);
    if (rc != TG3_OK) {
        pa_plan_release(plan);
        free(plan);
        return rc;
    }

    *out = plan;
    return TG3_OK;
}

TINYGLTF3_API void tg3_property_plan_free(tg3_property_plan *plan) {
    if (!plan) return;
    pa_plan_release(plan);
    free(plan);
}

/* ----------------------------------------------------------------------
 * Frame init / uninit
 * ---------------------------------------------------------------------- */

TINYGLTF3_API tg3_error_code tg3_property_frame_init(
    const tg3_property_plan *plan, tg3_property_frame *frame) {
    pa_frame_priv *pr;
    uint32_t mc, cc;

    if (!plan || !frame) {
        return TG3_ERR_INVALID_VALUE;
    }
    if (frame->tg3_priv != NULL || frame->materials != NULL || frame->cameras != NULL) {
        pa_push(NULL, TG3_ERR_INVALID_VALUE, "frame already initialized");
        return TG3_ERR_INVALID_VALUE;
    }
    mc = plan->model.materials_count;
    cc = plan->model.cameras_count;

    pr = (pa_frame_priv *)calloc(1, sizeof(*pr));
    if (!pr) return TG3_ERR_OUT_OF_MEMORY;
    pr->plan = plan;

    frame->materials = (tg3_material_uniforms *)calloc(mc ? mc : 1u,
                                                       sizeof(tg3_material_uniforms));
    frame->cameras = (tg3_camera_uniforms *)calloc(cc ? cc : 1u,
                                                   sizeof(tg3_camera_uniforms));
    pr->mat_tmp = (tg3_material_uniforms *)calloc(mc ? mc : 1u,
                                                  sizeof(tg3_material_uniforms));
    pr->cam_tmp = (tg3_camera_uniforms *)calloc(cc ? cc : 1u,
                                                sizeof(tg3_camera_uniforms));
    pr->camst = (pa_cam_state *)calloc(cc ? cc : 1u, sizeof(pa_cam_state));

    if ((mc && !frame->materials) || (cc && !frame->cameras) ||
        (mc && !pr->mat_tmp) || (cc && !pr->cam_tmp) || (cc && !pr->camst) ||
        (!frame->materials || !frame->cameras || !pr->mat_tmp ||
         !pr->cam_tmp || !pr->camst)) {
        free(frame->materials);
        free(frame->cameras);
        free(pr->mat_tmp);
        free(pr->cam_tmp);
        free(pr->camst);
        free(pr);
        memset(frame, 0, sizeof(*frame));
        return TG3_ERR_OUT_OF_MEMORY;
    }

    frame->material_count = mc;
    frame->camera_count = cc;
    frame->tg3_priv = pr;
    return TG3_OK;
}

TINYGLTF3_API void tg3_property_frame_uninit(tg3_property_frame *frame) {
    pa_frame_priv *pr;
    if (!frame) return;
    pr = (pa_frame_priv *)frame->tg3_priv;
    if (pr) {
        free(pr->mat_tmp);
        free(pr->cam_tmp);
        free(pr->camst);
        free(pr);
    }
    free(frame->materials);
    free(frame->cameras);
    memset(frame, 0, sizeof(*frame));
}

/* ----------------------------------------------------------------------
 * Evaluation, validation and projection
 * ---------------------------------------------------------------------- */

static int pa_material_uniform_valid(const tg3_material_uniforms *u) {
    uint32_t i;
    for (i = 0; i < 4; ++i) {
        if (!pa_finite(u->base_color_factor[i]) ||
            u->base_color_factor[i] < 0.0 || u->base_color_factor[i] > 1.0) {
            return 0;
        }
    }
    if (!pa_finite(u->metallic_factor) || u->metallic_factor < 0.0 ||
        u->metallic_factor > 1.0) return 0;
    if (!pa_finite(u->roughness_factor) || u->roughness_factor < 0.0 ||
        u->roughness_factor > 1.0) return 0;
    return 1;
}

static int pa_camera_state_valid(const pa_cam_state *s) {
    if (!pa_finite(s->yfov) || s->yfov <= 0.0) return 0;
    if (!pa_finite(s->znear) || s->znear <= 0.0) return 0;
    if (!pa_finite(s->aspect) || s->aspect <= 0.0) return 0;
    if (s->has_zfar) {
        if (!pa_finite(s->zfar) || s->zfar <= 0.0) return 0;
        if (s->zfar <= s->znear) return 0;
    }
    return 1;
}

/* glTF right-handed / OpenGL column-major perspective matrix (API.md). */
static void pa_make_projection(const pa_cam_state *s, double m[16]) {
    double f = 1.0 / tan(s->yfov * 0.5);
    int i;
    for (i = 0; i < 16; ++i) m[i] = 0.0;
    m[0] = f / s->aspect;
    m[5] = f;
    m[11] = -1.0;
    if (s->has_zfar) {
        double denom = s->znear - s->zfar;
        m[10] = (s->zfar + s->znear) / denom;
        m[14] = 2.0 * s->zfar * s->znear / denom;
    } else {
        m[10] = -1.0;
        m[14] = -2.0 * s->znear;
    }
}

static int pa_matrix_finite(const double m[16]) {
    int i;
    for (i = 0; i < 16; ++i) {
        if (!pa_finite(m[i])) return 0;
    }
    return 1;
}

/* Evaluate one prepared curve at `time` seconds into out[0..width-1].
 * Clamps to the endpoint keyframes outside the time range. */
static int pa_curve_sample(const pa_curve *c, double time, double *out) {
    uint32_t K = c->keys;
    uint32_t w = c->width;
    uint32_t lo, hi, i, cc;

    if (K == 0 || w == 0 || w > 4 || !pa_finite(time)) return 0;

    if (time <= c->times[0]) {
        for (cc = 0; cc < w; ++cc) out[cc] = c->values[cc];
        return 1;
    }
    if (time >= c->times[K - 1]) {
        for (cc = 0; cc < w; ++cc) out[cc] = c->values[(size_t)(K - 1) * w + cc];
        return 1;
    }

    lo = 0;
    hi = K - 1;
    while (hi - lo > 1) {
        uint32_t mid = lo + (hi - lo) / 2u;
        if (c->times[mid] <= time) lo = mid;
        else hi = mid;
    }
    i = lo;
    {
        double dt = c->times[i + 1] - c->times[i];
        double u;
        if (!(dt > 0.0) || !pa_finite(dt)) return 0;
        u = (time - c->times[i]) / dt;
        if (!pa_finite(u) || u < 0.0 || u > 1.0) return 0;

        if (c->interp == PA_INTERP_STEP) {
            for (cc = 0; cc < w; ++cc) out[cc] = c->values[(size_t)i * w + cc];
            return 1;
        }

        if (c->interp == PA_INTERP_LINEAR) {
            for (cc = 0; cc < w; ++cc) {
                double a = c->values[(size_t)i * w + cc];
                double b = c->values[(size_t)(i + 1) * w + cc];
                out[cc] = a + (b - a) * u;
            }
            return 1;
        }

        /* CUBICSPLINE Hermite. Stored tangents are per-second derivatives;
         * they must be scaled by the adjacent keyframe time delta. */
        {
            double u2 = u * u;
            double u3 = u2 * u;
            double h00 = 2.0 * u3 - 3.0 * u2 + 1.0;
            double h10 = u3 - 2.0 * u2 + u;
            double h01 = -2.0 * u3 + 3.0 * u2;
            double h11 = u3 - u2;
            for (cc = 0; cc < w; ++cc) {
                double v0 = c->values[(size_t)i * w + cc];
                double v1 = c->values[(size_t)(i + 1) * w + cc];
                double out_tan = c->tout[(size_t)i * w + cc] * dt;
                double in_tan = c->tin[(size_t)(i + 1) * w + cc] * dt;
                out[cc] = h00 * v0 + h10 * out_tan + h01 * v1 + h11 * in_tan;
            }
        }
    }
    for (cc = 0; cc < w; ++cc) {
        if (!pa_finite(out[cc])) return 0;
    }
    return 1;
}

TINYGLTF3_API tg3_error_code tg3_property_plan_sample(
    const tg3_property_plan *plan, uint32_t clip, double time,
    double viewport_aspect, tg3_property_frame *frame,
    tg3_error_stack *errors) {
    pa_frame_priv *pr;
    uint32_t mc, cc;
    uint32_t i, k;

    if (!plan || !frame || !frame->tg3_priv) {
        pa_push(errors, TG3_ERR_INVALID_VALUE, "sample: plan/frame is NULL or frame is not initialized");
        return TG3_ERR_INVALID_VALUE;
    }
    pr = (pa_frame_priv *)frame->tg3_priv;
    if (pr->plan != plan) {
        pa_push(errors, TG3_ERR_INVALID_VALUE, "sample: frame was initialized for a different plan");
        return TG3_ERR_INVALID_VALUE;
    }
    if (clip >= plan->clip_count) {
        pa_push(errors, TG3_ERR_INVALID_INDEX, "sample: clip (animation) index out of range");
        return TG3_ERR_INVALID_INDEX;
    }
    if (!pa_finite(time)) {
        pa_push(errors, TG3_ERR_INVALID_VALUE, "sample: time must be finite");
        return TG3_ERR_INVALID_VALUE;
    }
    if (!pa_finite(viewport_aspect) || viewport_aspect <= 0.0) {
        pa_push(errors, TG3_ERR_INVALID_VALUE,
                "sample: viewport_aspect must be finite and positive");
        return TG3_ERR_INVALID_VALUE;
    }

    mc = plan->model.materials_count;
    cc = plan->model.cameras_count;
    if (frame->material_count != mc || frame->camera_count != cc) {
        pa_push(errors, TG3_ERR_INVALID_VALUE, "sample: frame counts do not match the plan model");
        return TG3_ERR_INVALID_VALUE;
    }

    /* Baseline reset from the ORIGINAL parsed model every call. The model
     * itself is only read, never modified. */
    for (i = 0; i < mc; ++i) {
        const tg3_pbr_metallic_roughness *pbr =
            &plan->model.materials[i].pbr_metallic_roughness;
        tg3_material_uniforms *u = &pr->mat_tmp[i];
        memcpy(u->base_color_factor, pbr->base_color_factor, 4 * sizeof(double));
        u->metallic_factor = pbr->metallic_factor;
        u->roughness_factor = pbr->roughness_factor;
    }
    for (i = 0; i < cc; ++i) {
        const tg3_perspective_camera *pc = &plan->model.cameras[i].perspective;
        pa_cam_state *st = &pr->camst[i];
        st->yfov = pc->yfov;
        st->znear = pc->znear;
        st->zfar = pc->zfar;
        st->has_zfar = plan->cam_has_zfar[i];
        st->has_aspect = plan->cam_has_aspect[i];
        st->aspect = st->has_aspect ? pc->aspect_ratio : viewport_aspect;
    }

    /* Apply every binding of the requested clip into private scratch. */
    for (k = plan->clip_start[clip]; k < plan->clip_start[clip + 1]; ++k) {
        const pa_binding *b = &plan->bindings[k];
        double vals[4];
        if (!pa_curve_sample(&b->curve, time, vals)) {
            pa_push(errors, TG3_ERR_INVALID_ACCESSOR,
                    "sample: curve evaluation failed (non-finite or out-of-range time)");
            return TG3_ERR_INVALID_VALUE;
        }
        switch (b->kind) {
            case PA_K_MAT_BASE:
                for (i = 0; i < 4; ++i) pr->mat_tmp[b->object].base_color_factor[i] = vals[i];
                break;
            case PA_K_MAT_COMP:
                pr->mat_tmp[b->object].base_color_factor[b->comp] = vals[0];
                break;
            case PA_K_MAT_METALLIC:
                pr->mat_tmp[b->object].metallic_factor = vals[0];
                break;
            case PA_K_MAT_ROUGH:
                pr->mat_tmp[b->object].roughness_factor = vals[0];
                break;
            case PA_K_CAM_YFOV:
                pr->camst[b->object].yfov = vals[0];
                break;
            case PA_K_CAM_ZNEAR:
                pr->camst[b->object].znear = vals[0];
                break;
            case PA_K_CAM_ZFAR:
                pr->camst[b->object].zfar = vals[0];
                break;
            case PA_K_CAM_ASPECT:
                pr->camst[b->object].aspect = vals[0];
                break;
            default:
                pa_push(errors, TG3_ERR_INVALID_VALUE, "sample: unknown binding kind");
                return TG3_ERR_INVALID_VALUE;
        }
    }

    /* Validate the complete resulting state before touching the public frame. */
    for (i = 0; i < mc; ++i) {
        if (!pa_material_uniform_valid(&pr->mat_tmp[i])) {
            pa_push(errors, TG3_ERR_INVALID_VALUE,
                    "sample: animated material factor is outside [0,1] or non-finite");
            return TG3_ERR_INVALID_VALUE;
        }
    }
    for (i = 0; i < cc; ++i) {
        pa_cam_state *st = &pr->camst[i];
        if (!pa_camera_state_valid(st)) {
            pa_push(errors, TG3_ERR_INVALID_VALUE,
                    "sample: camera yfov/znear/zfar/aspect relationship is invalid");
            return TG3_ERR_INVALID_VALUE;
        }
        pa_make_projection(st, pr->cam_tmp[i].projection);
        if (!pa_matrix_finite(pr->cam_tmp[i].projection)) {
            pa_push(errors, TG3_ERR_INVALID_VALUE,
                    "sample: computed camera projection contains a non-finite entry");
            return TG3_ERR_INVALID_VALUE;
        }
    }

    /* Commit only after the whole clip evaluated and validated successfully,
     * so a failed sample leaves the caller-visible frame unchanged. */
    if (mc > 0) {
        memcpy(frame->materials, pr->mat_tmp,
               (size_t)mc * sizeof(tg3_material_uniforms));
    }
    if (cc > 0) {
        memcpy(frame->cameras, pr->cam_tmp,
               (size_t)cc * sizeof(tg3_camera_uniforms));
    }
    return TG3_OK;
}
