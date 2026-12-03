#ifndef TINYGLTF3_SOURCE_INCLUDED_FROM_HEADER
#include "tiny_gltf_v3.h"
#endif
#ifdef TINYGLTF3_NO_STDLIB
#ifndef TINYGLTF_JSON_NO_STDLIB
#define TINYGLTF_JSON_NO_STDLIB
#endif
#endif
#ifndef TINYGLTF_JSON_MALLOC
#define TINYGLTF_JSON_MALLOC(sz) TINYGLTF3_MALLOC(sz)
#endif
#ifndef TINYGLTF_JSON_REALLOC
#define TINYGLTF_JSON_REALLOC(ptr, sz) TINYGLTF3_REALLOC((ptr), (sz))
#endif
#ifndef TINYGLTF_JSON_FREE
#define TINYGLTF_JSON_FREE(ptr) TINYGLTF3_FREE(ptr)
#endif
#define TINYGLTF_JSON_C_IMPLEMENTATION
#include "tinygltf_json_c.h"

#include <inttypes.h>
#ifndef TINYGLTF3_NO_STDLIB
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#endif

static void *tg3__memcpy(void *dst, const void *src, size_t size) {
#ifndef TINYGLTF3_NO_STDLIB
    return memcpy(dst, src, size);
#else
    unsigned char *d = (unsigned char *)dst;
    const unsigned char *s = (const unsigned char *)src;
    while (size--) *d++ = *s++;
    return dst;
#endif
}

static void *tg3__memset(void *dst, int value, size_t size) {
#ifndef TINYGLTF3_NO_STDLIB
    return memset(dst, value, size);
#else
    unsigned char *d = (unsigned char *)dst;
    while (size--) *d++ = (unsigned char)value;
    return dst;
#endif
}

static int tg3__memcmp(const void *a, const void *b, size_t size) {
#ifndef TINYGLTF3_NO_STDLIB
    return memcmp(a, b, size);
#else
    const unsigned char *pa = (const unsigned char *)a;
    const unsigned char *pb = (const unsigned char *)b;
    while (size--) {
        if (*pa != *pb) return (int)*pa - (int)*pb;
        ++pa;
        ++pb;
    }
    return 0;
#endif
}

static size_t tg3__strlen(const char *s) {
#ifndef TINYGLTF3_NO_STDLIB
    return strlen(s);
#else
    const char *p = s;
    while (*p) ++p;
    return (size_t)(p - s);
#endif
}

static void *tg3__memchr(const void *s, int c, size_t size) {
#ifndef TINYGLTF3_NO_STDLIB
    return (void *)memchr(s, c, size);
#else
    const unsigned char *p = (const unsigned char *)s;
    unsigned char ch = (unsigned char)c;
    while (size--) {
        if (*p == ch) return (void *)p;
        ++p;
    }
    return NULL;
#endif
}

static int tg3__isfinite(double v) {
    uint64_t bits = 0;
    tg3__memcpy(&bits, &v, sizeof(bits));
    return (bits & 0x7ff0000000000000ULL) != 0x7ff0000000000000ULL;
}

static double tg3__fabs(double v) {
    uint64_t bits = 0;
    tg3__memcpy(&bits, &v, sizeof(bits));
    bits &= 0x7fffffffffffffffULL;
    tg3__memcpy(&v, &bits, sizeof(v));
    return v;
}

static int tg3__vsnprintf(char *buf, size_t size, const char *fmt, va_list ap) {
#ifndef TINYGLTF3_NO_STDLIB
    return vsnprintf(buf, size, fmt, ap);
#else
    size_t i = 0;
    (void)ap;
    if (size == 0) return 0;
    while (fmt[i] && i + 1u < size) {
        buf[i] = fmt[i];
        ++i;
    }
    buf[i] = '\0';
    return (int)i;
#endif
}

#ifndef TINYGLTF3_MEMCPY
#define TINYGLTF3_MEMCPY(dst, src, size) tg3__memcpy((dst), (src), (size))
#endif
#ifndef TINYGLTF3_MEMSET
#define TINYGLTF3_MEMSET(dst, value, size) tg3__memset((dst), (value), (size))
#endif
#ifndef TINYGLTF3_MEMCMP
#define TINYGLTF3_MEMCMP(a, b, size) tg3__memcmp((a), (b), (size))
#endif
#ifndef TINYGLTF3_STRLEN
#define TINYGLTF3_STRLEN(s) tg3__strlen((s))
#endif
#ifndef TINYGLTF3_MEMCHR
#define TINYGLTF3_MEMCHR(s, c, size) tg3__memchr((s), (c), (size))
#endif

#define TG3__ARENA_DEFAULT_BLOCK_SIZE (256u * 1024u)
#define TG3__ARENA_ALIGNMENT 8u

typedef struct tg3__arena_block {
    struct tg3__arena_block *next;
    uint8_t *base;
    size_t used;
    size_t capacity;
} tg3__arena_block;

typedef struct tg3_arena tg3_arena;

struct tg3_arena {
    tg3__arena_block *head;
    tg3__arena_block *current;
    size_t total_allocated;
    size_t memory_budget;
    size_t max_single_alloc;
    size_t block_size;
    tg3_allocator alloc;
};

typedef struct tg3__parse_ctx {
    tg3_arena *arena;
    tg3_error_stack *errors;
    tg3_parse_options opts;
    const char *base_dir;
    uint32_t base_dir_len;
    const uint8_t *bin_data;
    uint64_t bin_size;
    int32_t is_binary;
} tg3__parse_ctx;

struct tg3_writer {
    tg3_write_chunk_fn chunk_fn;
    void *user_data;
    tg3_write_options options;
    tg3json_value root;
    int begun;
};

static void *tg3__default_alloc(size_t size, void *ud) {
    (void)size;
    (void)ud;
    return TINYGLTF3_MALLOC(size);
}

static void *tg3__default_realloc(void *ptr, size_t old_size, size_t new_size, void *ud) {
    (void)ptr;
    (void)old_size;
    (void)new_size;
    (void)ud;
    return TINYGLTF3_REALLOC(ptr, new_size);
}

static void tg3__default_free(void *ptr, size_t size, void *ud) {
    (void)size;
    (void)ud;
    TINYGLTF3_FREE(ptr);
}

static tg3_arena *tg3__arena_create(const tg3_memory_config *config) {
    tg3_allocator alloc;
    tg3_arena *arena;
    if (config && config->allocator.alloc) {
        alloc = config->allocator;
    } else {
        alloc.alloc = tg3__default_alloc;
        alloc.realloc = tg3__default_realloc;
        alloc.free = tg3__default_free;
        alloc.user_data = NULL;
    }

    arena = (tg3_arena *)alloc.alloc(sizeof(tg3_arena), alloc.user_data);
    if (!arena) return NULL;
    TINYGLTF3_MEMSET(arena, 0, sizeof(*arena));
    arena->alloc = alloc;
    arena->block_size = (config && config->arena_block_size > 0)
                            ? (size_t)config->arena_block_size
                            : (size_t)TG3__ARENA_DEFAULT_BLOCK_SIZE;
    arena->memory_budget = (config && config->memory_budget > 0)
                               ? (size_t)config->memory_budget
                               : (size_t)TINYGLTF3_MAX_MEMORY_BYTES;
    arena->max_single_alloc = (config && config->max_single_alloc > 0)
                                  ? (size_t)config->max_single_alloc
                                  : 0;
    return arena;
}

static tg3__arena_block *tg3__arena_new_block(tg3_arena *arena, size_t min_size) {
    size_t cap = arena->block_size;
    void *raw;
    tg3__arena_block *block;
    if (cap < min_size) cap = min_size;
    if (arena->max_single_alloc && cap > arena->max_single_alloc) return NULL;
    if (arena->total_allocated + sizeof(tg3__arena_block) + cap > arena->memory_budget) return NULL;

    raw = arena->alloc.alloc(sizeof(tg3__arena_block) + cap, arena->alloc.user_data);
    if (!raw) return NULL;
    block = (tg3__arena_block *)raw;
    block->next = NULL;
    block->base = (uint8_t *)raw + sizeof(tg3__arena_block);
    block->used = 0;
    block->capacity = cap;
    arena->total_allocated += sizeof(tg3__arena_block) + cap;

    if (arena->current) arena->current->next = block;
    else arena->head = block;
    arena->current = block;
    return block;
}

static void *tg3__arena_alloc(tg3_arena *arena, size_t size) {
    tg3__arena_block *block;
    void *ptr;
    if (!arena || size == 0) return NULL;
    if (arena->max_single_alloc && size > arena->max_single_alloc) return NULL;
    size = (size + (TG3__ARENA_ALIGNMENT - 1u)) & ~(size_t)(TG3__ARENA_ALIGNMENT - 1u);
    block = arena->current;
    if (!block || (block->used + size > block->capacity)) {
        block = tg3__arena_new_block(arena, size);
        if (!block) return NULL;
    }
    ptr = block->base + block->used;
    block->used += size;
    return ptr;
}

static char *tg3__arena_strdup(tg3_arena *arena, const char *s, size_t len) {
    char *dst;
    if (!s) return NULL;
    dst = (char *)tg3__arena_alloc(arena, len + 1);
    if (!dst) return NULL;
    if (len > 0) TINYGLTF3_MEMCPY(dst, s, len);
    dst[len] = '\0';
    return dst;
}

static tg3_str tg3__arena_str(tg3_arena *arena, const char *s, uint32_t len) {
    tg3_str out;
    out.data = tg3__arena_strdup(arena, s, len);
    out.len = out.data ? len : 0;
    return out;
}

static void tg3__arena_destroy(tg3_arena *arena) {
    tg3_allocator alloc;
    tg3__arena_block *block;
    if (!arena) return;
    alloc = arena->alloc;
    block = arena->head;
    while (block) {
        tg3__arena_block *next = block->next;
        alloc.free(block, sizeof(tg3__arena_block) + block->capacity, alloc.user_data);
        block = next;
    }
    alloc.free(arena, sizeof(*arena), alloc.user_data);
}

static void tg3__error_push(tg3_error_stack *es, tg3_severity sev,
                            tg3_error_code code, const char *msg,
                            const char *json_path, int64_t byte_offset) {
    tg3_error_entry *entry;
    tg3_error_entry *new_entries;
    uint32_t new_cap;
    if (!es) return;
    if (es->count >= es->capacity) {
        new_cap = es->capacity ? es->capacity * 2u : 16u;
        new_entries = (tg3_error_entry *)TINYGLTF3_REALLOC(es->entries, new_cap * sizeof(tg3_error_entry));
        if (!new_entries) return;
        es->entries = new_entries;
        es->capacity = new_cap;
    }
    entry = &es->entries[es->count++];
    entry->severity = sev;
    entry->code = code;
    entry->message = msg;
    entry->json_path = json_path;
    entry->byte_offset = byte_offset;
    if (sev == TG3_SEVERITY_ERROR) es->has_error = 1;
}

static void tg3__error_pushf(tg3_error_stack *es, tg3_arena *arena,
                             tg3_severity sev, tg3_error_code code,
                             const char *json_path, const char *fmt, ...) {
    char buf[1024];
    int n;
    va_list ap;
    const char *msg = buf;
    if (!es) return;
    va_start(ap, fmt);
    n = tg3__vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    if (n < 0) n = 0;
    if ((size_t)n >= sizeof(buf)) n = (int)(sizeof(buf) - 1u);
    if (arena) {
        char *dup = tg3__arena_strdup(arena, buf, (size_t)n);
        if (dup) msg = dup;
    }
    tg3__error_push(es, sev, code, msg, json_path, -1);
}

TINYGLTF3_API int32_t tg3_errors_has_error(const tg3_error_stack *es) { return es ? es->has_error : 0; }
TINYGLTF3_API uint32_t tg3_errors_count(const tg3_error_stack *es) { return es ? es->count : 0; }
TINYGLTF3_API const tg3_error_entry *tg3_errors_get(const tg3_error_stack *es, uint32_t index) {
    if (!es || index >= es->count) return NULL;
    return &es->entries[index];
}
TINYGLTF3_API void tg3_error_stack_init(tg3_error_stack *es) { if (es) TINYGLTF3_MEMSET(es, 0, sizeof(*es)); }
TINYGLTF3_API void tg3_error_stack_free(tg3_error_stack *es) {
    if (!es) return;
    TINYGLTF3_FREE(es->entries);
    TINYGLTF3_MEMSET(es, 0, sizeof(*es));
}

TINYGLTF3_API void tg3_parse_options_init(tg3_parse_options *options) {
    if (!options) return;
    TINYGLTF3_MEMSET(options, 0, sizeof(*options));
    options->required_sections = TG3_REQUIRE_VERSION;
    options->strictness = TG3_PERMISSIVE;
    options->memory.memory_budget = TINYGLTF3_MAX_MEMORY_BYTES;
    options->memory.arena_block_size = TG3__ARENA_DEFAULT_BLOCK_SIZE;
    options->max_external_file_size = 0;
    options->validate_indices = 1;
    options->validate_ranges = 1;
}

TINYGLTF3_API void tg3_write_options_init(tg3_write_options *options) {
    if (!options) return;
    TINYGLTF3_MEMSET(options, 0, sizeof(*options));
    options->pretty_print = 1;
    options->memory.memory_budget = TINYGLTF3_MAX_MEMORY_BYTES;
    options->memory.arena_block_size = TG3__ARENA_DEFAULT_BLOCK_SIZE;
}

TINYGLTF3_API int32_t tg3_component_size(int32_t component_type) {
    switch (component_type) {
        case TG3_COMPONENT_TYPE_BYTE:
        case TG3_COMPONENT_TYPE_UNSIGNED_BYTE: return 1;
        case TG3_COMPONENT_TYPE_SHORT:
        case TG3_COMPONENT_TYPE_UNSIGNED_SHORT: return 2;
        case TG3_COMPONENT_TYPE_INT:
        case TG3_COMPONENT_TYPE_UNSIGNED_INT:
        case TG3_COMPONENT_TYPE_FLOAT: return 4;
        case TG3_COMPONENT_TYPE_DOUBLE: return 8;
        default: return -1;
    }
}

TINYGLTF3_API int32_t tg3_num_components(int32_t type) {
    switch (type) {
        case TG3_TYPE_SCALAR: return 1;
        case TG3_TYPE_VEC2: return 2;
        case TG3_TYPE_VEC3: return 3;
        case TG3_TYPE_VEC4: return 4;
        case TG3_TYPE_MAT2: return 4;
        case TG3_TYPE_MAT3: return 9;
        case TG3_TYPE_MAT4: return 16;
        default: return -1;
    }
}

TINYGLTF3_API int32_t tg3_accessor_byte_stride(const tg3_accessor *accessor, const tg3_buffer_view *bv) {
    int32_t comp;
    int32_t num;
    if (bv && bv->byte_stride > 0) return (int32_t)bv->byte_stride;
    comp = tg3_component_size(accessor->component_type);
    num = tg3_num_components(accessor->type);
    if (comp < 0 || num < 0) return -1;
    return comp * num;
}

/* Verified core: string comparison by pointer. The public by-value entry
 * points below are thin wrappers; keeping the core pointer-based avoids
 * struct-by-value ABI modelling in formal/GlTF/C (see formal/README.md). */
static int32_t tg3__str_eq(const tg3_str *a, const tg3_str *b) {
    if (a->len != b->len) return 0;
    if (a->len == 0) return 1;
    return TINYGLTF3_MEMCMP(a->data, b->data, a->len) == 0 ? 1 : 0;
}

TINYGLTF3_API int32_t tg3_str_equals(tg3_str a, tg3_str b) {
    return tg3__str_eq(&a, &b);
}

TINYGLTF3_API int32_t tg3_gltf_version_supported(const char *version, uint32_t len) {
    uint32_t i;
    /* "2.<digits>": any 2.x minor version is accepted (glTF minor versions
     * are backward compatible). */
    if (!version || len < 3) return 0;
    if (version[0] != '2' || version[1] != '.') return 0;
    for (i = 2; i < len; ++i) {
        if (version[i] < '0' || version[i] > '9') return 0;
    }
    return 1;
}

static int32_t tg3__str_eq_cstr(const tg3_str *a, const char *b) {
    uint32_t blen;
    if (!b) return a->len == 0 ? 1 : 0;
    blen = (uint32_t)TINYGLTF3_STRLEN(b);
    if (a->len != blen) return 0;
    if (a->len == 0) return 1;
    return TINYGLTF3_MEMCMP(a->data, b, a->len) == 0 ? 1 : 0;
}

TINYGLTF3_API int32_t tg3_str_equals_cstr(tg3_str a, const char *b) {
    return tg3__str_eq_cstr(&a, b);
}

static int tg3__b64_decode_char(unsigned char c) {
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    if (c == '+') return 62;
    if (c == '/') return 63;
    return -1;
}

/* Verified core: decoded length of `n` base64 characters after `=` padding
 * has been stripped: `n * 3 / 4`. */
static size_t tg3__b64_decoded_len(size_t n) {
    return (n * 3u) / 4u;
}

/* Verified core: decode `input_len` base64 characters into `out` (capacity
 * `out_cap`), skipping characters outside the alphabet. Returns the number of
 * bytes written. No allocation, no globals. */
static size_t tg3__b64_decode_into(const char *input, size_t input_len,
                                   uint8_t *out, size_t out_cap) {
    size_t i;
    size_t j = 0;
    uint32_t accum = 0;
    int bits = 0;
    for (i = 0; i < input_len; ++i) {
        int val = tg3__b64_decode_char((unsigned char)input[i]);
        if (val < 0) continue;
        accum = (accum << 6) | (uint32_t)val;
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            if (j < out_cap) out[j] = (uint8_t)((accum >> bits) & 0xFFu);
            j += 1u;
        }
    }
    return j;
}

static uint8_t *tg3__b64_decode(const char *input, size_t input_len, size_t *out_len, tg3_arena *arena) {
    uint8_t *out;
    size_t decoded_len;
    if (input_len == 0) {
        *out_len = 0;
        return NULL;
    }
    while (input_len > 0 && input[input_len - 1] == '=') --input_len;
    decoded_len = tg3__b64_decoded_len(input_len);
    out = (uint8_t *)tg3__arena_alloc(arena, decoded_len + 1u);
    if (!out) {
        *out_len = 0;
        return NULL;
    }
    *out_len = tg3__b64_decode_into(input, input_len, out, decoded_len);
    return out;
}

TINYGLTF3_API int32_t tg3_is_data_uri(const char *uri, uint32_t len) {
    return (uri && len >= 5u && TINYGLTF3_MEMCMP(uri, "data:", 5) == 0) ? 1 : 0;
}

typedef struct tg3__data_uri_result {
    const char *data_start;
    size_t data_len;
    char mime_type[64];
} tg3__data_uri_result;

static int tg3__parse_data_uri(const char *uri, uint32_t uri_len, tg3__data_uri_result *result) {
    const char *p;
    const char *end;
    const char *semi;
    size_t mime_len;
    if (!uri || uri_len < 5u || TINYGLTF3_MEMCMP(uri, "data:", 5) != 0) return 0;
    p = uri + 5;
    end = uri + uri_len;
    semi = p;
    while (semi < end && *semi != ';') ++semi;
    if (semi >= end) return 0;
    mime_len = (size_t)(semi - p);
    if (mime_len >= sizeof(result->mime_type)) mime_len = sizeof(result->mime_type) - 1u;
    TINYGLTF3_MEMCPY(result->mime_type, p, mime_len);
    result->mime_type[mime_len] = '\0';
    p = semi + 1;
    if ((size_t)(end - p) < 7u || TINYGLTF3_MEMCMP(p, "base64,", 7) != 0) return 0;
    p += 7;
    result->data_start = p;
    result->data_len = (size_t)(end - p);
    return 1;
}

static uint8_t *tg3__decode_data_uri(tg3_arena *arena, const char *uri, uint32_t uri_len,
                                     size_t *out_len, char *out_mime, size_t out_mime_cap) {
    tg3__data_uri_result dr;
    size_t mlen;
    if (!tg3__parse_data_uri(uri, uri_len, &dr)) {
        *out_len = 0;
        return NULL;
    }
    if (out_mime && out_mime_cap > 0) {
        mlen = TINYGLTF3_STRLEN(dr.mime_type);
        if (mlen >= out_mime_cap) mlen = out_mime_cap - 1u;
        TINYGLTF3_MEMCPY(out_mime, dr.mime_type, mlen);
        out_mime[mlen] = '\0';
    }
    return tg3__b64_decode(dr.data_start, dr.data_len, out_len, arena);
}

#if defined(TINYGLTF3_ENABLE_FS) && !defined(TINYGLTF3_NO_STDLIB)
static int32_t tg3__fs_file_exists(const char *path, uint32_t path_len, void *ud) {
    FILE *fp;
    (void)path_len; (void)ud;
    fp = fopen(path, "rb");
    if (!fp) return 0;
    fclose(fp);
    return 1;
}

static int32_t tg3__fs_read_file(uint8_t **out_data, uint64_t *out_size,
                                 const char *path, uint32_t path_len, void *ud) {
    FILE *fp;
    long size;
    uint8_t *data;
    size_t nread;
    (void)path_len; (void)ud;
    *out_data = NULL;
    *out_size = 0;
    fp = fopen(path, "rb");
    if (!fp) return 0;
    if (fseek(fp, 0, SEEK_END) != 0) { fclose(fp); return 0; }
    size = ftell(fp);
    if (size < 0) { fclose(fp); return 0; }
    if (fseek(fp, 0, SEEK_SET) != 0) { fclose(fp); return 0; }
    data = (uint8_t *)TINYGLTF3_MALLOC((size_t)size);
    if (!data) { fclose(fp); return 0; }
    nread = fread(data, 1, (size_t)size, fp);
    fclose(fp);
    if (nread != (size_t)size) { TINYGLTF3_FREE(data); return 0; }
    *out_data = data;
    *out_size = (uint64_t)size;
    return 1;
}

static void tg3__fs_free_file(uint8_t *data, uint64_t size, void *ud) {
    (void)size; (void)ud; TINYGLTF3_FREE(data);
}

static int32_t tg3__fs_write_file(const char *path, uint32_t path_len,
                                  const uint8_t *data, uint64_t size, void *ud) {
    FILE *fp;
    size_t nwritten;
    (void)path_len; (void)ud;
    fp = fopen(path, "wb");
    if (!fp) return 0;
    nwritten = fwrite(data, 1, (size_t)size, fp);
    fclose(fp);
    return nwritten == (size_t)size ? 1 : 0;
}

static void tg3__set_default_fs(tg3_fs_callbacks *fs) {
    if (!fs->read_file) fs->read_file = tg3__fs_read_file;
    if (!fs->free_file) fs->free_file = tg3__fs_free_file;
    if (!fs->file_exists) fs->file_exists = tg3__fs_file_exists;
    if (!fs->write_file) fs->write_file = tg3__fs_write_file;
}
#endif

static void tg3__model_init(tg3_model *model) {
    TINYGLTF3_MEMSET(model, 0, sizeof(*model));
    model->default_scene = -1;
}

static int tg3__json_is_number(const tg3json_value *v) {
    return v && (v->type == TG3JSON_INT || v->type == TG3JSON_REAL);
}

static int tg3__json_number_to_int32(const tg3json_value *v, int32_t *out) {
    double real;
    int32_t converted;
    if (!tg3__json_is_number(v) || !out) return 0;
    if (v->type == TG3JSON_INT) {
        if (v->u.integer < INT32_MIN || v->u.integer > INT32_MAX) return 0;
        *out = (int32_t)v->u.integer;
        return 1;
    }
    real = v->u.real;
    if (!tg3__isfinite(real) || real < (double)INT32_MIN || real > (double)INT32_MAX) {
        return 0;
    }
    converted = (int32_t)real;
    if ((double)converted != real) return 0;
    *out = converted;
    return 1;
}

static int tg3__json_number_to_uint64(const tg3json_value *v, uint64_t *out) {
    double real;
    uint64_t converted;
    /* Doubles have a 53-bit mantissa, so 2^64 itself rounds up and would be UB
       on cast to uint64_t. Cap at the largest representable value strictly
       below 2^64 (== 2^64 - 2^11). */
    const double max_safe_uint64_real = 18446744073709547520.0;
    if (!tg3__json_is_number(v) || !out) return 0;
    if (v->type == TG3JSON_INT) {
        if (v->u.integer < 0) return 0;
        *out = (uint64_t)v->u.integer;
        return 1;
    }
    real = v->u.real;
    if (!tg3__isfinite(real) || real < 0.0 || real > max_safe_uint64_real) {
        return 0;
    }
    converted = (uint64_t)real;
    if ((double)converted != real) return 0;
    *out = converted;
    return 1;
}

static double tg3__json_number_to_double(const tg3json_value *v) {
    if (!v) return 0.0;
    if (v->type == TG3JSON_INT) return (double)v->u.integer;
    if (v->type == TG3JSON_REAL) return v->u.real;
    return 0.0;
}

static int tg3__json_is_object(const tg3json_value *v) { return v && v->type == TG3JSON_OBJECT; }
static int tg3__json_is_array(const tg3json_value *v) { return v && v->type == TG3JSON_ARRAY; }

static int tg3__u64_add_overflow(uint64_t a, uint64_t b, uint64_t *out) {
    if (a > UINT64_MAX - b) return 1;
    *out = a + b;
    return 0;
}

static int tg3__u64_mul_overflow(uint64_t a, uint64_t b, uint64_t *out) {
    if (a != 0 && b > UINT64_MAX / a) return 1;
    *out = a * b;
    return 0;
}

static int tg3__u64_fits_size(uint64_t v) {
#if SIZE_MAX < UINT64_MAX
    return v <= (uint64_t)SIZE_MAX;
#else
    (void)v;
    return 1;
#endif
}

static int tg3__json_has(const tg3json_value *o, const char *key) {
    return tg3json_object_get(o, key) ? 1 : 0;
}

static const tg3json_value *tg3__json_get(const tg3json_value *o, const char *key) {
    return tg3json_object_get(o, key);
}

static int tg3__parse_string(tg3__parse_ctx *ctx, const tg3json_value *o, const char *key,
                             tg3_str *out, int required, const char *parent) {
    const tg3json_value *it = tg3__json_get(o, key);
    if (!it) {
        if (required) {
            tg3__error_pushf(ctx->errors, ctx->arena, TG3_SEVERITY_ERROR, TG3_ERR_JSON_MISSING_FIELD,
                             parent, "Missing required field '%s'", key);
            return 0;
        }
        out->data = NULL;
        out->len = 0;
        return 1;
    }
    if (it->type != TG3JSON_STRING) {
        tg3__error_pushf(ctx->errors, ctx->arena, TG3_SEVERITY_ERROR, TG3_ERR_JSON_TYPE_MISMATCH,
                         parent, "Field '%s' must be a string", key);
        return 0;
    }
    *out = tg3__arena_str(ctx->arena, it->u.string.ptr, (uint32_t)it->u.string.len);
    return out->data != NULL || it->u.string.len == 0;
}

static int tg3__parse_int(tg3__parse_ctx *ctx, const tg3json_value *o, const char *key,
                          int32_t *out, int required, const char *parent) {
    const tg3json_value *it = tg3__json_get(o, key);
    if (!it) {
        if (required) {
            tg3__error_pushf(ctx->errors, ctx->arena, TG3_SEVERITY_ERROR, TG3_ERR_JSON_MISSING_FIELD,
                             parent, "Missing required field '%s'", key);
            return 0;
        }
        return 1;
    }
    if (!tg3__json_is_number(it)) {
        tg3__error_pushf(ctx->errors, ctx->arena, TG3_SEVERITY_ERROR, TG3_ERR_JSON_TYPE_MISMATCH,
                         parent, "Field '%s' must be a number", key);
        return 0;
    }
    if (!tg3__json_number_to_int32(it, out)) {
        tg3__error_pushf(ctx->errors, ctx->arena, TG3_SEVERITY_ERROR, TG3_ERR_JSON_TYPE_MISMATCH,
                         parent, "Field '%s' must be a finite int32-valued number", key);
        return 0;
    }
    return 1;
}

static int tg3__parse_uint64(tg3__parse_ctx *ctx, const tg3json_value *o, const char *key,
                             uint64_t *out, int required, const char *parent) {
    const tg3json_value *it = tg3__json_get(o, key);
    if (!it) {
        if (required) {
            tg3__error_pushf(ctx->errors, ctx->arena, TG3_SEVERITY_ERROR, TG3_ERR_JSON_MISSING_FIELD,
                             parent, "Missing required field '%s'", key);
            return 0;
        }
        return 1;
    }
    if (!tg3__json_is_number(it)) {
        tg3__error_pushf(ctx->errors, ctx->arena, TG3_SEVERITY_ERROR, TG3_ERR_JSON_TYPE_MISMATCH,
                         parent, "Field '%s' must be a number", key);
        return 0;
    }
    if (!tg3__json_number_to_uint64(it, out)) {
        tg3__error_pushf(ctx->errors, ctx->arena, TG3_SEVERITY_ERROR, TG3_ERR_JSON_TYPE_MISMATCH,
                         parent, "Field '%s' must be a finite uint64-valued number", key);
        return 0;
    }
    return 1;
}

static int tg3__parse_double(tg3__parse_ctx *ctx, const tg3json_value *o, const char *key,
                             double *out, int required, const char *parent) {
    const tg3json_value *it = tg3__json_get(o, key);
    if (!it) {
        if (required) {
            tg3__error_pushf(ctx->errors, ctx->arena, TG3_SEVERITY_ERROR, TG3_ERR_JSON_MISSING_FIELD,
                             parent, "Missing required field '%s'", key);
            return 0;
        }
        return 1;
    }
    if (!tg3__json_is_number(it)) {
        tg3__error_pushf(ctx->errors, ctx->arena, TG3_SEVERITY_ERROR, TG3_ERR_JSON_TYPE_MISMATCH,
                         parent, "Field '%s' must be a number", key);
        return 0;
    }
    *out = tg3__json_number_to_double(it);
    return 1;
}

static int tg3__parse_bool(tg3__parse_ctx *ctx, const tg3json_value *o, const char *key,
                           int32_t *out, int required, const char *parent) {
    const tg3json_value *it = tg3__json_get(o, key);
    if (!it) {
        if (required) {
            tg3__error_pushf(ctx->errors, ctx->arena, TG3_SEVERITY_ERROR, TG3_ERR_JSON_MISSING_FIELD,
                             parent, "Missing required field '%s'", key);
            return 0;
        }
        return 1;
    }
    if (it->type != TG3JSON_BOOL) {
        tg3__error_pushf(ctx->errors, ctx->arena, TG3_SEVERITY_ERROR, TG3_ERR_JSON_TYPE_MISMATCH,
                         parent, "Field '%s' must be a boolean", key);
        return 0;
    }
    *out = it->u.boolean ? 1 : 0;
    return 1;
}

static int tg3__parse_number_array(tg3__parse_ctx *ctx, const tg3json_value *o, const char *key,
                                   const double **out, uint32_t *out_count,
                                   int required, const char *parent) {
    const tg3json_value *it = tg3__json_get(o, key);
    size_t count;
    size_t i;
    double *arr;
    if (!it) {
        if (required) {
            tg3__error_pushf(ctx->errors, ctx->arena, TG3_SEVERITY_ERROR, TG3_ERR_JSON_MISSING_FIELD,
                             parent, "Missing required field '%s'", key);
            return 0;
        }
        *out = NULL;
        *out_count = 0;
        return 1;
    }
    if (!tg3__json_is_array(it)) {
        tg3__error_pushf(ctx->errors, ctx->arena, TG3_SEVERITY_ERROR, TG3_ERR_JSON_TYPE_MISMATCH,
                         parent, "Field '%s' must be an array", key);
        return 0;
    }
    count = tg3json_array_size(it);
    if (count == 0) {
        *out = NULL;
        *out_count = 0;
        return 1;
    }
    arr = (double *)tg3__arena_alloc(ctx->arena, count * sizeof(double));
    if (!arr) {
        tg3__error_push(ctx->errors, TG3_SEVERITY_ERROR, TG3_ERR_OUT_OF_MEMORY,
                        "OOM allocating number array", parent, -1);
        return 0;
    }
    for (i = 0; i < count; ++i) {
        arr[i] = tg3__json_number_to_double(tg3json_array_get(it, i));
    }
    *out = arr;
    *out_count = (uint32_t)count;
    return 1;
}

static int tg3__parse_int_array(tg3__parse_ctx *ctx, const tg3json_value *o, const char *key,
                                const int32_t **out, uint32_t *out_count,
                                int required, const char *parent) {
    const tg3json_value *it = tg3__json_get(o, key);
    size_t count;
    size_t i;
    int32_t *arr;
    if (!it) {
        if (required) {
            tg3__error_pushf(ctx->errors, ctx->arena, TG3_SEVERITY_ERROR, TG3_ERR_JSON_MISSING_FIELD,
                             parent, "Missing required field '%s'", key);
            return 0;
        }
        *out = NULL;
        *out_count = 0;
        return 1;
    }
    if (!tg3__json_is_array(it)) {
        tg3__error_pushf(ctx->errors, ctx->arena, TG3_SEVERITY_ERROR, TG3_ERR_JSON_TYPE_MISMATCH,
                         parent, "Field '%s' must be an array", key);
        return 0;
    }
    count = tg3json_array_size(it);
    if (count == 0) {
        *out = NULL;
        *out_count = 0;
        return 1;
    }
    arr = (int32_t *)tg3__arena_alloc(ctx->arena, count * sizeof(int32_t));
    if (!arr) {
        tg3__error_push(ctx->errors, TG3_SEVERITY_ERROR, TG3_ERR_OUT_OF_MEMORY,
                        "OOM allocating int array", parent, -1);
        return 0;
    }
    for (i = 0; i < count; ++i) {
        const tg3json_value *item = tg3json_array_get(it, i);
        if (!item || !tg3__json_number_to_int32(item, &arr[i])) {
            tg3__error_pushf(ctx->errors, ctx->arena, TG3_SEVERITY_ERROR,
                             TG3_ERR_JSON_TYPE_MISMATCH, parent,
                             "Field '%s' element %u must be a finite int32-valued number",
                             key, (unsigned)i);
            return 0;
        }
    }
    *out = arr;
    *out_count = (uint32_t)count;
    return 1;
}

static void tg3__parse_number_to_fixed(const tg3json_value *o, const char *key,
                                       double *out, uint32_t max_count) {
    const tg3json_value *it = tg3__json_get(o, key);
    size_t count;
    size_t i;
    if (!tg3__json_is_array(it)) return;
    count = tg3json_array_size(it);
    if (count > max_count) count = max_count;
    for (i = 0; i < count; ++i) {
        const tg3json_value *item = tg3json_array_get(it, i);
        if (!item) continue;
        out[i] = tg3__json_number_to_double(item);
    }
}

static int tg3__parse_string_array(tg3__parse_ctx *ctx, const tg3json_value *o, const char *key,
                                   const tg3_str **out, uint32_t *out_count,
                                   int required, const char *parent) {
    const tg3json_value *it = tg3__json_get(o, key);
    size_t count;
    size_t i;
    tg3_str *arr;
    if (!it) {
        if (required) {
            tg3__error_pushf(ctx->errors, ctx->arena, TG3_SEVERITY_ERROR, TG3_ERR_JSON_MISSING_FIELD,
                             parent, "Missing required field '%s'", key);
            return 0;
        }
        *out = NULL;
        *out_count = 0;
        return 1;
    }
    if (!tg3__json_is_array(it)) return 0;
    count = tg3json_array_size(it);
    if (count == 0) {
        *out = NULL;
        *out_count = 0;
        return 1;
    }
    arr = (tg3_str *)tg3__arena_alloc(ctx->arena, count * sizeof(tg3_str));
    if (!arr) return 0;
    for (i = 0; i < count; ++i) {
        const tg3json_value *item = tg3json_array_get(it, i);
        if (!item || item->type != TG3JSON_STRING) {
            arr[i].data = NULL;
            arr[i].len = 0;
            continue;
        }
        arr[i] = tg3__arena_str(ctx->arena, item->u.string.ptr, (uint32_t)item->u.string.len);
    }
    *out = arr;
    *out_count = (uint32_t)count;
    return 1;
}

static tg3_value tg3__json_to_value(tg3__parse_ctx *ctx, const tg3json_value *j) {
    tg3_value v;
    size_t i;
    TINYGLTF3_MEMSET(&v, 0, sizeof(v));
    if (!j) return v;
    switch (j->type) {
        case TG3JSON_NULL:
            v.type = TG3_VALUE_NULL;
            break;
        case TG3JSON_BOOL:
            v.type = TG3_VALUE_BOOL;
            v.bool_val = j->u.boolean ? 1 : 0;
            break;
        case TG3JSON_INT:
            v.type = TG3_VALUE_INT;
            v.int_val = j->u.integer;
            break;
        case TG3JSON_REAL:
            v.type = TG3_VALUE_REAL;
            v.real_val = j->u.real;
            break;
        case TG3JSON_STRING:
            v.type = TG3_VALUE_STRING;
            v.string_val = tg3__arena_str(ctx->arena, j->u.string.ptr, (uint32_t)j->u.string.len);
            break;
        case TG3JSON_ARRAY:
            v.type = TG3_VALUE_ARRAY;
            if (j->u.array.count > 0) {
                tg3_value *arr = (tg3_value *)tg3__arena_alloc(ctx->arena, j->u.array.count * sizeof(tg3_value));
                if (arr) {
                    for (i = 0; i < j->u.array.count; ++i) arr[i] = tg3__json_to_value(ctx, &j->u.array.items[i]);
                    v.array_data = arr;
                    v.array_count = (uint32_t)j->u.array.count;
                }
            }
            break;
        case TG3JSON_OBJECT:
            v.type = TG3_VALUE_OBJECT;
            if (j->u.object.count > 0) {
                tg3_kv_pair *pairs = (tg3_kv_pair *)tg3__arena_alloc(ctx->arena, j->u.object.count * sizeof(tg3_kv_pair));
                if (pairs) {
                    for (i = 0; i < j->u.object.count; ++i) {
                        pairs[i].key = tg3__arena_str(ctx->arena, j->u.object.items[i].key,
                                                      (uint32_t)j->u.object.items[i].key_len);
                        pairs[i].value = tg3__json_to_value(ctx, j->u.object.items[i].value);
                    }
                    v.object_data = pairs;
                    v.object_count = (uint32_t)j->u.object.count;
                }
            }
            break;
    }
    return v;
}

static void tg3__parse_extras_and_extensions(tg3__parse_ctx *ctx, const tg3json_value *o,
                                             tg3_extras_ext *ee) {
    const tg3json_value *extras_it;
    const tg3json_value *ext_it;
    TINYGLTF3_MEMSET(ee, 0, sizeof(*ee));
    extras_it = tg3__json_get(o, "extras");
    if (extras_it) {
        if (!ctx->opts.skip_extras_values) {
            tg3_value *ev = (tg3_value *)tg3__arena_alloc(ctx->arena, sizeof(tg3_value));
            if (ev) {
                *ev = tg3__json_to_value(ctx, extras_it);
                ee->extras = ev;
            }
        }
        if (ctx->opts.store_original_json) {
            size_t raw_len = 0;
            char *raw = tg3json_stringify(extras_it, &raw_len);
            if (raw) {
                ee->extras_json = tg3__arena_str(ctx->arena, raw, (uint32_t)raw_len);
                TINYGLTF3_FREE(raw);
            }
        }
    }
    ext_it = tg3__json_get(o, "extensions");
    if (tg3__json_is_object(ext_it)) {
        size_t count = tg3json_object_size(ext_it);
        size_t i;
        if (count > 0) {
            tg3_extension *exts = (tg3_extension *)tg3__arena_alloc(ctx->arena, count * sizeof(tg3_extension));
            if (exts) {
                for (i = 0; i < count; ++i) {
                    const tg3json_object_entry *entry = tg3json_object_at(ext_it, i);
                    TINYGLTF3_MEMSET(&exts[i], 0, sizeof(exts[i]));
                    exts[i].name = tg3__arena_str(ctx->arena, entry->key, (uint32_t)entry->key_len);
                    if (!ctx->opts.skip_extras_values) {
                        exts[i].value = tg3__json_to_value(ctx, entry->value);
                    } else {
                        exts[i].value.type = TG3_VALUE_NULL;
                    }
                }
                ee->extensions = exts;
                ee->extensions_count = (uint32_t)count;
            }
        }
        if (ctx->opts.store_original_json) {
            size_t raw_len = 0;
            char *raw = tg3json_stringify(ext_it, &raw_len);
            if (raw) {
                ee->extensions_json = tg3__arena_str(ctx->arena, raw, (uint32_t)raw_len);
                TINYGLTF3_FREE(raw);
            }
        }
    }
    /* glTF 2.1 unique id */
    {
        const tg3json_value *idv = tg3__json_get(o, "id");
        if (idv && idv->type == TG3JSON_STRING) {
            ee->id = tg3__arena_str(ctx->arena, idv->u.string.ptr, (uint32_t)idv->u.string.len);
        }
    }
}

static void tg3__init_texture_info(tg3_texture_info *ti) { TINYGLTF3_MEMSET(ti, 0, sizeof(*ti)); ti->index = -1; }
static void tg3__init_normal_texture_info(tg3_normal_texture_info *ti) { TINYGLTF3_MEMSET(ti, 0, sizeof(*ti)); ti->index = -1; ti->scale = 1.0; }
static void tg3__init_occlusion_texture_info(tg3_occlusion_texture_info *ti) { TINYGLTF3_MEMSET(ti, 0, sizeof(*ti)); ti->index = -1; ti->strength = 1.0; }
static void tg3__init_pbr(tg3_pbr_metallic_roughness *pbr) {
    TINYGLTF3_MEMSET(pbr, 0, sizeof(*pbr));
    pbr->base_color_factor[0] = 1.0; pbr->base_color_factor[1] = 1.0;
    pbr->base_color_factor[2] = 1.0; pbr->base_color_factor[3] = 1.0;
    pbr->metallic_factor = 1.0; pbr->roughness_factor = 1.0;
    tg3__init_texture_info(&pbr->base_color_texture);
    tg3__init_texture_info(&pbr->metallic_roughness_texture);
}
static void tg3__init_node(tg3_node *n) {
    TINYGLTF3_MEMSET(n, 0, sizeof(*n));
    n->camera = -1; n->skin = -1; n->mesh = -1; n->light = -1; n->emitter = -1;
    n->rotation[3] = 1.0; n->scale[0] = 1.0; n->scale[1] = 1.0; n->scale[2] = 1.0;
    n->matrix[0] = 1.0; n->matrix[5] = 1.0; n->matrix[10] = 1.0; n->matrix[15] = 1.0;
}

static int tg3__parse_asset(tg3__parse_ctx *ctx, const tg3json_value *o, tg3_asset *asset) {
    TINYGLTF3_MEMSET(asset, 0, sizeof(*asset));
    tg3__parse_string(ctx, o, "version", &asset->version, 0, "/asset");
    tg3__parse_string(ctx, o, "generator", &asset->generator, 0, "/asset");
    tg3__parse_string(ctx, o, "minVersion", &asset->min_version, 0, "/asset");
    tg3__parse_string(ctx, o, "copyright", &asset->copyright, 0, "/asset");
    tg3__parse_extras_and_extensions(ctx, o, &asset->ext);
    /* version validation */
    if (asset->version.data && asset->version.len > 0) {
        if (!tg3_gltf_version_supported(asset->version.data, asset->version.len)) {
            tg3__error_pushf(ctx->errors, ctx->arena, TG3_SEVERITY_ERROR,
                            TG3_ERR_INVALID_VALUE, "/asset",
                            "Unsupported glTF version '%.*s' (expected 2.x)",
                            (int)asset->version.len, asset->version.data);
            return 0;
        }
    }
    return 1;
}

static int tg3__parse_texture_info(tg3__parse_ctx *ctx, const tg3json_value *o,
                                   const char *key, tg3_texture_info *ti) {
    const tg3json_value *it = tg3__json_get(o, key);
    tg3__init_texture_info(ti);
    if (!it) return 1;
    if (!tg3__json_is_object(it)) return 0;
    tg3__parse_int(ctx, it, "index", &ti->index, 0, key);
    tg3__parse_int(ctx, it, "texCoord", &ti->tex_coord, 0, key);
    tg3__parse_extras_and_extensions(ctx, it, &ti->ext);
    return 1;
}

static int tg3__parse_normal_texture_info(tg3__parse_ctx *ctx, const tg3json_value *o,
                                          const char *key, tg3_normal_texture_info *ti) {
    const tg3json_value *it = tg3__json_get(o, key);
    tg3__init_normal_texture_info(ti);
    if (!it) return 1;
    if (!tg3__json_is_object(it)) return 0;
    tg3__parse_int(ctx, it, "index", &ti->index, 0, key);
    tg3__parse_int(ctx, it, "texCoord", &ti->tex_coord, 0, key);
    tg3__parse_double(ctx, it, "scale", &ti->scale, 0, key);
    tg3__parse_extras_and_extensions(ctx, it, &ti->ext);
    return 1;
}

static int tg3__parse_occlusion_texture_info(tg3__parse_ctx *ctx, const tg3json_value *o,
                                             const char *key, tg3_occlusion_texture_info *ti) {
    const tg3json_value *it = tg3__json_get(o, key);
    tg3__init_occlusion_texture_info(ti);
    if (!it) return 1;
    if (!tg3__json_is_object(it)) return 0;
    tg3__parse_int(ctx, it, "index", &ti->index, 0, key);
    tg3__parse_int(ctx, it, "texCoord", &ti->tex_coord, 0, key);
    tg3__parse_double(ctx, it, "strength", &ti->strength, 0, key);
    tg3__parse_extras_and_extensions(ctx, it, &ti->ext);
    return 1;
}

static int tg3__accessor_type_from_string(const char *s, size_t len) {
    if (len == 6 && TINYGLTF3_MEMCMP(s, "SCALAR", 6) == 0) return TG3_TYPE_SCALAR;
    if (len == 4 && TINYGLTF3_MEMCMP(s, "VEC2", 4) == 0) return TG3_TYPE_VEC2;
    if (len == 4 && TINYGLTF3_MEMCMP(s, "VEC3", 4) == 0) return TG3_TYPE_VEC3;
    if (len == 4 && TINYGLTF3_MEMCMP(s, "VEC4", 4) == 0) return TG3_TYPE_VEC4;
    if (len == 4 && TINYGLTF3_MEMCMP(s, "MAT2", 4) == 0) return TG3_TYPE_MAT2;
    if (len == 4 && TINYGLTF3_MEMCMP(s, "MAT3", 4) == 0) return TG3_TYPE_MAT3;
    if (len == 4 && TINYGLTF3_MEMCMP(s, "MAT4", 4) == 0) return TG3_TYPE_MAT4;
    return -1;
}

static int tg3__parse_accessor_sparse(tg3__parse_ctx *ctx, const tg3json_value *o,
                                      tg3_accessor_sparse *sparse) {
    const tg3json_value *it = tg3__json_get(o, "sparse");
    TINYGLTF3_MEMSET(sparse, 0, sizeof(*sparse));
    sparse->indices.buffer_view = -1;
    sparse->values.buffer_view = -1;
    if (!it) return 1;
    if (!tg3__json_is_object(it)) return 0;
    sparse->is_sparse = 1;
    tg3__parse_int(ctx, it, "count", &sparse->count, 1, "/sparse");
    {
        const tg3json_value *idx_it = tg3__json_get(it, "indices");
        if (tg3__json_is_object(idx_it)) {
            uint64_t bo = 0;
            tg3__parse_int(ctx, idx_it, "bufferView", &sparse->indices.buffer_view, 1, "/sparse/indices");
            tg3__parse_int(ctx, idx_it, "componentType", &sparse->indices.component_type, 1, "/sparse/indices");
            tg3__parse_uint64(ctx, idx_it, "byteOffset", &bo, 0, "/sparse/indices");
            sparse->indices.byte_offset = bo;
            tg3__parse_extras_and_extensions(ctx, idx_it, &sparse->indices.ext);
        }
    }
    {
        const tg3json_value *val_it = tg3__json_get(it, "values");
        if (tg3__json_is_object(val_it)) {
            uint64_t bo = 0;
            tg3__parse_int(ctx, val_it, "bufferView", &sparse->values.buffer_view, 1, "/sparse/values");
            tg3__parse_uint64(ctx, val_it, "byteOffset", &bo, 0, "/sparse/values");
            sparse->values.byte_offset = bo;
            tg3__parse_extras_and_extensions(ctx, val_it, &sparse->values.ext);
        }
    }
    tg3__parse_extras_and_extensions(ctx, it, &sparse->ext);
    return 1;
}

static int tg3__parse_accessor(tg3__parse_ctx *ctx, const tg3json_value *o, tg3_accessor *acc) {
    tg3_str type_str;
    uint64_t bo = 0;
    uint64_t cnt = 0;
    TINYGLTF3_MEMSET(acc, 0, sizeof(*acc));
    acc->buffer_view = -1;
    acc->component_type = -1;
    acc->type = -1;
    tg3__parse_string(ctx, o, "name", &acc->name, 0, "/accessor");
    tg3__parse_int(ctx, o, "bufferView", &acc->buffer_view, 0, "/accessor");
    tg3__parse_uint64(ctx, o, "byteOffset", &bo, 0, "/accessor");
    acc->byte_offset = bo;
    tg3__parse_bool(ctx, o, "normalized", &acc->normalized, 0, "/accessor");
    tg3__parse_int(ctx, o, "componentType", &acc->component_type, 1, "/accessor");
    tg3__parse_uint64(ctx, o, "count", &cnt, 1, "/accessor");
    acc->count = cnt;
    type_str.data = NULL; type_str.len = 0;
    tg3__parse_string(ctx, o, "type", &type_str, 1, "/accessor");
    if (type_str.data) acc->type = tg3__accessor_type_from_string(type_str.data, type_str.len);
    tg3__parse_number_array(ctx, o, "min", &acc->min_values, &acc->min_values_count, 0, "/accessor");
    tg3__parse_number_array(ctx, o, "max", &acc->max_values, &acc->max_values_count, 0, "/accessor");
    tg3__parse_accessor_sparse(ctx, o, &acc->sparse);
    tg3__parse_extras_and_extensions(ctx, o, &acc->ext);
    return 1;
}

/* Reject URIs that could escape base_dir or smuggle a different path through
 * path-resolution layers. Returns 1 if the URI is safe to concatenate with
 * base_dir, 0 if it must be rejected. */
static int tg3__uri_is_safe(const char *uri, uint32_t uri_len) {
    uint32_t i;
    if (!uri || uri_len == 0) return 0;
    /* No NUL bytes — fopen would truncate; protects against smuggling. */
    if (TINYGLTF3_MEMCHR(uri, '\0', uri_len) != NULL) return 0;
    /* Reject absolute paths (POSIX and Windows). */
    if (uri[0] == '/' || uri[0] == '\\') return 0;
    /* Reject Windows drive prefixes like "C:". */
    if (uri_len >= 2 && uri[1] == ':' &&
        ((uri[0] >= 'A' && uri[0] <= 'Z') || (uri[0] >= 'a' && uri[0] <= 'z'))) {
        return 0;
    }
    /* Reject any ".." segment, separator-aware on both / and \. */
    for (i = 0; i + 1 < uri_len; ++i) {
        if (uri[i] == '.' && uri[i + 1] == '.') {
            int at_start = (i == 0) || uri[i - 1] == '/' || uri[i - 1] == '\\';
            int at_end = (i + 2 == uri_len) || uri[i + 2] == '/' || uri[i + 2] == '\\';
            if (at_start && at_end) return 0;
        }
    }
    return 1;
}

static int tg3__load_external_file(tg3__parse_ctx *ctx, uint8_t **out_data, uint64_t *out_size,
                                   const char *uri, uint32_t uri_len) {
    char path_buf[4096];
    uint32_t path_len = 0;
    int32_t ok;
    if (!ctx->opts.fs.read_file) {
        tg3__error_push(ctx->errors, TG3_SEVERITY_ERROR, TG3_ERR_FS_NOT_AVAILABLE,
                        "No filesystem callbacks available", NULL, -1);
        return 0;
    }
    if (!tg3__uri_is_safe(uri, uri_len)) {
        tg3__error_push(ctx->errors, TG3_SEVERITY_ERROR, TG3_ERR_INVALID_VALUE,
                        "External URI rejected (absolute path, '..' segment, or NUL byte)",
                        NULL, -1);
        return 0;
    }
    /* Saturating bounds check: path_buf is fixed-size; subtract instead of add
     * so 32-bit size_t cannot wrap. */
    if (uri_len >= sizeof(path_buf)) return 0;
    if (ctx->base_dir_len > 0) {
        if (ctx->base_dir_len >= sizeof(path_buf) - uri_len - 1u) return 0;
        TINYGLTF3_MEMCPY(path_buf, ctx->base_dir, ctx->base_dir_len);
        path_len = ctx->base_dir_len;
        if (path_len > 0 && path_buf[path_len - 1u] != '/' && path_buf[path_len - 1u] != '\\') {
            path_buf[path_len++] = '/';
        }
    }
    if (path_len + uri_len >= sizeof(path_buf)) return 0;
    TINYGLTF3_MEMCPY(path_buf + path_len, uri, uri_len);
    path_len += uri_len;
    path_buf[path_len] = '\0';
    ok = ctx->opts.fs.read_file(out_data, out_size, path_buf, path_len, ctx->opts.fs.user_data);
    if (!ok) {
        tg3__error_pushf(ctx->errors, ctx->arena, TG3_SEVERITY_ERROR, TG3_ERR_FILE_READ,
                         NULL, "Failed to read file: %s", path_buf);
        return 0;
    }
    if (ctx->opts.max_external_file_size > 0 &&
        *out_size > ctx->opts.max_external_file_size) {
        if (ctx->opts.fs.free_file) {
            ctx->opts.fs.free_file(*out_data, *out_size, ctx->opts.fs.user_data);
        }
        tg3__error_pushf(ctx->errors, ctx->arena, TG3_SEVERITY_ERROR,
                         TG3_ERR_FILE_TOO_LARGE, NULL,
                         "External file %s exceeds max_external_file_size (%llu > %llu)",
                         path_buf, (unsigned long long)*out_size,
                         (unsigned long long)ctx->opts.max_external_file_size);
        *out_data = NULL;
        *out_size = 0;
        return 0;
    }
    return 1;
}

static int tg3__parse_buffer(tg3__parse_ctx *ctx, const tg3json_value *o,
                             tg3_buffer *buf, int32_t buf_idx) {
    uint64_t byte_length = 0;
    TINYGLTF3_MEMSET(buf, 0, sizeof(*buf));
    tg3__parse_string(ctx, o, "name", &buf->name, 0, "/buffer");
    tg3__parse_string(ctx, o, "uri", &buf->uri, 0, "/buffer");
    tg3__parse_uint64(ctx, o, "byteLength", &byte_length, 1, "/buffer");
    buf->byte_length = byte_length;
    if (ctx->is_binary && buf_idx == 0 && buf->uri.len == 0) {
        uint8_t *data;
        if (!ctx->bin_data || ctx->bin_size < byte_length) {
            tg3__error_push(ctx->errors, TG3_SEVERITY_ERROR, TG3_ERR_BUFFER_SIZE_MISMATCH,
                            "GLB BIN chunk missing or smaller than buffer.byteLength", NULL, -1);
            return 0;
        }
        if (ctx->opts.borrow_input_buffers) {
            buf->data.data = ctx->bin_data;
            buf->data.count = byte_length;
            tg3__parse_extras_and_extensions(ctx, o, &buf->ext);
            return 1;
        }
        if (!tg3__u64_fits_size(byte_length)) {
            tg3__error_push(ctx->errors, TG3_SEVERITY_ERROR, TG3_ERR_OUT_OF_MEMORY,
                            "buffer.byteLength exceeds addressable size", NULL, -1);
            return 0;
        }
        data = (uint8_t *)tg3__arena_alloc(ctx->arena, (size_t)byte_length);
        if (!data && byte_length > 0) {
            tg3__error_push(ctx->errors, TG3_SEVERITY_ERROR, TG3_ERR_OUT_OF_MEMORY,
                            "OOM for buffer data", NULL, -1);
            return 0;
        }
        if (byte_length > 0) TINYGLTF3_MEMCPY(data, ctx->bin_data, (size_t)byte_length);
        buf->data.data = data;
        buf->data.count = byte_length;
    } else if (buf->uri.len > 0) {
        if (tg3_is_data_uri(buf->uri.data, buf->uri.len)) {
            size_t decoded_len = 0;
            char mime[64];
            uint8_t *decoded;
            TINYGLTF3_MEMSET(mime, 0, sizeof(mime));
            decoded = tg3__decode_data_uri(ctx->arena, buf->uri.data, buf->uri.len, &decoded_len, mime, sizeof(mime));
            if (!decoded && byte_length > 0) {
                tg3__error_push(ctx->errors, TG3_SEVERITY_ERROR, TG3_ERR_DATA_URI_DECODE,
                                "Failed to decode buffer data URI", NULL, -1);
                return 0;
            }
            buf->data.data = decoded;
            buf->data.count = decoded_len;
        } else {
            uint8_t *file_data = NULL;
            uint64_t file_size = 0;
            if (tg3__load_external_file(ctx, &file_data, &file_size, buf->uri.data, buf->uri.len)) {
                uint8_t *data = NULL;
                if (!tg3__u64_fits_size(file_size)) {
                    tg3__error_push(ctx->errors, TG3_SEVERITY_ERROR, TG3_ERR_OUT_OF_MEMORY,
                                    "external buffer exceeds addressable size", NULL, -1);
                    if (ctx->opts.fs.free_file) ctx->opts.fs.free_file(file_data, file_size, ctx->opts.fs.user_data);
                    tg3__parse_extras_and_extensions(ctx, o, &buf->ext);
                    return 0;
                }
                data = (uint8_t *)tg3__arena_alloc(ctx->arena, (size_t)file_size);
                if (data) {
                    TINYGLTF3_MEMCPY(data, file_data, (size_t)file_size);
                    buf->data.data = data;
                    buf->data.count = file_size;
                } else if (file_size > 0) {
                    tg3__error_push(ctx->errors, TG3_SEVERITY_ERROR, TG3_ERR_OUT_OF_MEMORY,
                                    "OOM for external buffer data", NULL, -1);
                }
                if (ctx->opts.fs.free_file) ctx->opts.fs.free_file(file_data, file_size, ctx->opts.fs.user_data);
            }
        }
    }
    tg3__parse_extras_and_extensions(ctx, o, &buf->ext);
    return 1;
}

static int tg3__parse_buffer_view(tg3__parse_ctx *ctx, const tg3json_value *o, tg3_buffer_view *bv) {
    uint64_t val = 0;
    int32_t stride = 0;
    TINYGLTF3_MEMSET(bv, 0, sizeof(*bv));
    bv->buffer = -1;
    tg3__parse_string(ctx, o, "name", &bv->name, 0, "/bufferView");
    tg3__parse_int(ctx, o, "buffer", &bv->buffer, 1, "/bufferView");
    tg3__parse_uint64(ctx, o, "byteOffset", &val, 0, "/bufferView");
    bv->byte_offset = val;
    val = 0;
    tg3__parse_uint64(ctx, o, "byteLength", &val, 1, "/bufferView");
    bv->byte_length = val;
    tg3__parse_int(ctx, o, "byteStride", &stride, 0, "/bufferView");
    /* glTF spec: byteStride is 0 (tightly packed) or in [4, 252]. Reject
     * negatives so the (uint32_t) cast cannot wrap to 2^32-1 and propagate
     * into downstream size math; reject 1..3 so consumers that pre-allocate
     * `count * stride` cannot underallocate against a spec-non-conforming
     * stride. */
    if (stride != 0 && (stride < 4 || stride > 252)) {
        tg3__error_pushf(ctx->errors, ctx->arena, TG3_SEVERITY_ERROR,
                         TG3_ERR_INVALID_VALUE, "/bufferView",
                         "byteStride %d must be 0 or in [4, 252]", stride);
        return 0;
    }
    bv->byte_stride = (uint32_t)stride;
    tg3__parse_int(ctx, o, "target", &bv->target, 0, "/bufferView");
    tg3__parse_extras_and_extensions(ctx, o, &bv->ext);
    return 1;
}

static int tg3__parse_image(tg3__parse_ctx *ctx, const tg3json_value *o, tg3_image *img, int32_t img_idx) {
    (void)img_idx;
    TINYGLTF3_MEMSET(img, 0, sizeof(*img));
    img->width = -1; img->height = -1; img->component = -1; img->bits = -1; img->pixel_type = -1; img->buffer_view = -1;
    tg3__parse_string(ctx, o, "name", &img->name, 0, "/image");
    tg3__parse_string(ctx, o, "uri", &img->uri, 0, "/image");
    tg3__parse_string(ctx, o, "mimeType", &img->mime_type, 0, "/image");
    tg3__parse_int(ctx, o, "bufferView", &img->buffer_view, 0, "/image");
    if (ctx->opts.images_as_is) img->as_is = 1;
    tg3__parse_extras_and_extensions(ctx, o, &img->ext);
    return 1;
}

static int tg3__parse_sampler(tg3__parse_ctx *ctx, const tg3json_value *o, tg3_sampler *samp) {
    TINYGLTF3_MEMSET(samp, 0, sizeof(*samp));
    samp->min_filter = -1; samp->mag_filter = -1;
    samp->wrap_s = TG3_TEXTURE_WRAP_REPEAT; samp->wrap_t = TG3_TEXTURE_WRAP_REPEAT;
    tg3__parse_string(ctx, o, "name", &samp->name, 0, "/sampler");
    tg3__parse_int(ctx, o, "minFilter", &samp->min_filter, 0, "/sampler");
    tg3__parse_int(ctx, o, "magFilter", &samp->mag_filter, 0, "/sampler");
    tg3__parse_int(ctx, o, "wrapS", &samp->wrap_s, 0, "/sampler");
    tg3__parse_int(ctx, o, "wrapT", &samp->wrap_t, 0, "/sampler");
    tg3__parse_extras_and_extensions(ctx, o, &samp->ext);
    return 1;
}

static int tg3__parse_texture(tg3__parse_ctx *ctx, const tg3json_value *o, tg3_texture *tex) {
    TINYGLTF3_MEMSET(tex, 0, sizeof(*tex));
    tex->sampler = -1; tex->source = -1;
    tg3__parse_string(ctx, o, "name", &tex->name, 0, "/texture");
    tg3__parse_int(ctx, o, "sampler", &tex->sampler, 0, "/texture");
    tg3__parse_int(ctx, o, "source", &tex->source, 0, "/texture");
    tg3__parse_extras_and_extensions(ctx, o, &tex->ext);
    return 1;
}

static int tg3__parse_material(tg3__parse_ctx *ctx, const tg3json_value *o, tg3_material *mat) {
    const tg3json_value *pbr_it;
    const tg3json_value *ext_it;
    TINYGLTF3_MEMSET(mat, 0, sizeof(*mat));
    tg3__init_pbr(&mat->pbr_metallic_roughness);
    tg3__init_normal_texture_info(&mat->normal_texture);
    tg3__init_occlusion_texture_info(&mat->occlusion_texture);
    tg3__init_texture_info(&mat->emissive_texture);
    mat->alpha_cutoff = 0.5;
    tg3__parse_string(ctx, o, "name", &mat->name, 0, "/material");
    tg3__parse_number_to_fixed(o, "emissiveFactor", mat->emissive_factor, 3);
    {
        tg3_str alpha_mode;
        alpha_mode.data = NULL; alpha_mode.len = 0;
        tg3__parse_string(ctx, o, "alphaMode", &alpha_mode, 0, "/material");
        mat->alpha_mode = alpha_mode.len > 0 ? alpha_mode : tg3__arena_str(ctx->arena, "OPAQUE", 6);
    }
    tg3__parse_double(ctx, o, "alphaCutoff", &mat->alpha_cutoff, 0, "/material");
    tg3__parse_bool(ctx, o, "doubleSided", &mat->double_sided, 0, "/material");
    pbr_it = tg3__json_get(o, "pbrMetallicRoughness");
    if (tg3__json_is_object(pbr_it)) {
        tg3__parse_number_to_fixed(pbr_it, "baseColorFactor", mat->pbr_metallic_roughness.base_color_factor, 4);
        tg3__parse_double(ctx, pbr_it, "metallicFactor", &mat->pbr_metallic_roughness.metallic_factor, 0, "/material/pbrMetallicRoughness");
        tg3__parse_double(ctx, pbr_it, "roughnessFactor", &mat->pbr_metallic_roughness.roughness_factor, 0, "/material/pbrMetallicRoughness");
        tg3__parse_texture_info(ctx, pbr_it, "baseColorTexture", &mat->pbr_metallic_roughness.base_color_texture);
        tg3__parse_texture_info(ctx, pbr_it, "metallicRoughnessTexture", &mat->pbr_metallic_roughness.metallic_roughness_texture);
        tg3__parse_extras_and_extensions(ctx, pbr_it, &mat->pbr_metallic_roughness.ext);
    }
    tg3__parse_normal_texture_info(ctx, o, "normalTexture", &mat->normal_texture);
    tg3__parse_occlusion_texture_info(ctx, o, "occlusionTexture", &mat->occlusion_texture);
    tg3__parse_texture_info(ctx, o, "emissiveTexture", &mat->emissive_texture);
    ext_it = tg3__json_get(o, "extensions");
    if (tg3__json_is_object(ext_it)) {
        const tg3json_value *lod_it = tg3json_object_get(ext_it, "MSFT_lod");
        if (tg3__json_is_object(lod_it)) {
            tg3__parse_int_array(ctx, lod_it, "ids", &mat->lods, &mat->lods_count, 0, "/material/extensions/MSFT_lod");
        }
    }
    tg3__parse_extras_and_extensions(ctx, o, &mat->ext);
    return 1;
}

static int tg3__parse_primitive(tg3__parse_ctx *ctx, const tg3json_value *o, tg3_primitive *prim) {
    const tg3json_value *attr_it;
    const tg3json_value *targets_it;
    TINYGLTF3_MEMSET(prim, 0, sizeof(*prim));
    prim->material = -1; prim->indices = -1; prim->mode = TG3_MODE_TRIANGLES;
    tg3__parse_int(ctx, o, "material", &prim->material, 0, "/primitive");
    tg3__parse_int(ctx, o, "indices", &prim->indices, 0, "/primitive");
    tg3__parse_int(ctx, o, "mode", &prim->mode, 0, "/primitive");
    attr_it = tg3__json_get(o, "attributes");
    if (tg3__json_is_object(attr_it)) {
        size_t count = tg3json_object_size(attr_it);
        if (count > 0) {
            size_t i;
            tg3_str_int_pair *attrs = (tg3_str_int_pair *)tg3__arena_alloc(ctx->arena, count * sizeof(tg3_str_int_pair));
            if (attrs) {
                for (i = 0; i < count; ++i) {
                    const tg3json_object_entry *entry = tg3json_object_at(attr_it, i);
                    attrs[i].key = tg3__arena_str(ctx->arena, entry->key, (uint32_t)entry->key_len);
                    if (!tg3__json_number_to_int32(entry->value, &attrs[i].value)) {
                        tg3__error_pushf(ctx->errors, ctx->arena, TG3_SEVERITY_ERROR,
                                         TG3_ERR_JSON_TYPE_MISMATCH, "/primitive/attributes",
                                         "Attribute '%s' must be a finite int32-valued number",
                                         entry->key ? entry->key : "");
                        attrs[i].value = 0;
                    }
                }
                prim->attributes = attrs;
                prim->attributes_count = (uint32_t)count;
            }
        }
    }
    targets_it = tg3__json_get(o, "targets");
    if (tg3__json_is_array(targets_it)) {
        size_t tcount = tg3json_array_size(targets_it);
        if (tcount > 0) {
            size_t ti;
            const tg3_str_int_pair **target_arrays = (const tg3_str_int_pair **)tg3__arena_alloc(ctx->arena, tcount * sizeof(tg3_str_int_pair *));
            uint32_t *target_counts = (uint32_t *)tg3__arena_alloc(ctx->arena, tcount * sizeof(uint32_t));
            if (target_arrays && target_counts) {
                for (ti = 0; ti < tcount; ++ti) {
                    const tg3json_value *target_obj = tg3json_array_get(targets_it, ti);
                    size_t acount;
                    size_t ai;
                    tg3_str_int_pair *tattrs;
                    if (!tg3__json_is_object(target_obj)) {
                        target_arrays[ti] = NULL;
                        target_counts[ti] = 0;
                        continue;
                    }
                    acount = tg3json_object_size(target_obj);
                    tattrs = (tg3_str_int_pair *)tg3__arena_alloc(ctx->arena, acount * sizeof(tg3_str_int_pair));
                    if (tattrs) {
                        for (ai = 0; ai < acount; ++ai) {
                            const tg3json_object_entry *entry = tg3json_object_at(target_obj, ai);
                            tattrs[ai].key = tg3__arena_str(ctx->arena, entry->key, (uint32_t)entry->key_len);
                            if (!tg3__json_number_to_int32(entry->value, &tattrs[ai].value)) {
                                tg3__error_pushf(ctx->errors, ctx->arena, TG3_SEVERITY_ERROR,
                                                 TG3_ERR_JSON_TYPE_MISMATCH, "/primitive/targets",
                                                 "Target attribute '%s' must be a finite int32-valued number",
                                                 entry->key ? entry->key : "");
                                tattrs[ai].value = 0;
                            }
                        }
                    }
                    target_arrays[ti] = tattrs;
                    /* On arena OOM tattrs may be NULL; keep count consistent so
                     * the index validator and downstream consumers don't deref. */
                    target_counts[ti] = tattrs ? (uint32_t)acount : 0u;
                }
                prim->targets = target_arrays;
                prim->target_attribute_counts = target_counts;
                prim->targets_count = (uint32_t)tcount;
            }
        }
    }
    tg3__parse_extras_and_extensions(ctx, o, &prim->ext);
    return 1;
}

static int tg3__parse_mesh(tg3__parse_ctx *ctx, const tg3json_value *o, tg3_mesh *mesh) {
    const tg3json_value *prim_it = tg3__json_get(o, "primitives");
    TINYGLTF3_MEMSET(mesh, 0, sizeof(*mesh));
    tg3__parse_string(ctx, o, "name", &mesh->name, 0, "/mesh");
    if (tg3__json_is_array(prim_it)) {
        size_t count = tg3json_array_size(prim_it);
        if (count > 0) {
            size_t i;
            tg3_primitive *prims = (tg3_primitive *)tg3__arena_alloc(ctx->arena, count * sizeof(tg3_primitive));
            if (prims) {
                for (i = 0; i < count; ++i) tg3__parse_primitive(ctx, tg3json_array_get(prim_it, i), &prims[i]);
                mesh->primitives = prims;
                mesh->primitives_count = (uint32_t)count;
            }
        }
    }
    tg3__parse_number_array(ctx, o, "weights", &mesh->weights, &mesh->weights_count, 0, "/mesh");
    tg3__parse_extras_and_extensions(ctx, o, &mesh->ext);
    return 1;
}

static int tg3__parse_node(tg3__parse_ctx *ctx, const tg3json_value *o, tg3_node *node) {
    const tg3json_value *ext_it;
    tg3__init_node(node);
    tg3__parse_string(ctx, o, "name", &node->name, 0, "/node");
    tg3__parse_int(ctx, o, "camera", &node->camera, 0, "/node");
    tg3__parse_int(ctx, o, "skin", &node->skin, 0, "/node");
    tg3__parse_int(ctx, o, "mesh", &node->mesh, 0, "/node");
    tg3__parse_int_array(ctx, o, "children", &node->children, &node->children_count, 0, "/node");
    if (tg3__json_has(o, "matrix")) { tg3__parse_number_to_fixed(o, "matrix", node->matrix, 16); node->has_matrix = 1; }
    if (tg3__json_has(o, "translation")) tg3__parse_number_to_fixed(o, "translation", node->translation, 3);
    if (tg3__json_has(o, "rotation")) tg3__parse_number_to_fixed(o, "rotation", node->rotation, 4);
    if (tg3__json_has(o, "scale")) tg3__parse_number_to_fixed(o, "scale", node->scale, 3);
    tg3__parse_number_array(ctx, o, "weights", &node->weights, &node->weights_count, 0, "/node");
    ext_it = tg3__json_get(o, "extensions");
    if (tg3__json_is_object(ext_it)) {
        const tg3json_value *khr_lights = tg3json_object_get(ext_it, "KHR_lights_punctual");
        const tg3json_value *khr_audio = tg3json_object_get(ext_it, "KHR_audio");
        const tg3json_value *msft_lod = tg3json_object_get(ext_it, "MSFT_lod");
        if (tg3__json_is_object(khr_lights)) tg3__parse_int(ctx, khr_lights, "light", &node->light, 0, "/node/extensions/KHR_lights_punctual");
        if (tg3__json_is_object(khr_audio)) tg3__parse_int(ctx, khr_audio, "emitter", &node->emitter, 0, "/node/extensions/KHR_audio");
        if (tg3__json_is_object(msft_lod)) tg3__parse_int_array(ctx, msft_lod, "ids", &node->lods, &node->lods_count, 0, "/node/extensions/MSFT_lod");
    }
    tg3__parse_extras_and_extensions(ctx, o, &node->ext);
    return 1;
}

static int tg3__parse_skin(tg3__parse_ctx *ctx, const tg3json_value *o, tg3_skin *skin) {
    TINYGLTF3_MEMSET(skin, 0, sizeof(*skin));
    skin->inverse_bind_matrices = -1; skin->skeleton = -1;
    tg3__parse_string(ctx, o, "name", &skin->name, 0, "/skin");
    tg3__parse_int(ctx, o, "inverseBindMatrices", &skin->inverse_bind_matrices, 0, "/skin");
    tg3__parse_int(ctx, o, "skeleton", &skin->skeleton, 0, "/skin");
    tg3__parse_int_array(ctx, o, "joints", &skin->joints, &skin->joints_count, 1, "/skin");
    tg3__parse_extras_and_extensions(ctx, o, &skin->ext);
    return 1;
}

static int tg3__parse_animation(tg3__parse_ctx *ctx, const tg3json_value *o, tg3_animation *anim) {
    const tg3json_value *ch_it = tg3__json_get(o, "channels");
    const tg3json_value *samp_it = tg3__json_get(o, "samplers");
    TINYGLTF3_MEMSET(anim, 0, sizeof(*anim));
    tg3__parse_string(ctx, o, "name", &anim->name, 0, "/animation");
    if (tg3__json_is_array(ch_it)) {
        size_t count = tg3json_array_size(ch_it);
        if (count > 0) {
            size_t i;
            tg3_animation_channel *channels = (tg3_animation_channel *)tg3__arena_alloc(ctx->arena, count * sizeof(tg3_animation_channel));
            if (channels) {
                for (i = 0; i < count; ++i) {
                    const tg3json_value *item = tg3json_array_get(ch_it, i);
                    const tg3json_value *tgt_it;
                    TINYGLTF3_MEMSET(&channels[i], 0, sizeof(channels[i]));
                    channels[i].sampler = -1;
                    channels[i].target.node = -1;
                    tg3__parse_int(ctx, item, "sampler", &channels[i].sampler, 1, "/animation/channel");
                    tgt_it = tg3__json_get(item, "target");
                    if (tg3__json_is_object(tgt_it)) {
                        tg3__parse_int(ctx, tgt_it, "node", &channels[i].target.node, 0, "/animation/channel/target");
                        tg3__parse_string(ctx, tgt_it, "path", &channels[i].target.path, 1, "/animation/channel/target");
                        tg3__parse_extras_and_extensions(ctx, tgt_it, &channels[i].target.ext);
                    }
                    tg3__parse_extras_and_extensions(ctx, item, &channels[i].ext);
                }
                anim->channels = channels;
                anim->channels_count = (uint32_t)count;
            }
        }
    }
    if (tg3__json_is_array(samp_it)) {
        size_t count = tg3json_array_size(samp_it);
        if (count > 0) {
            size_t i;
            tg3_animation_sampler *samplers = (tg3_animation_sampler *)tg3__arena_alloc(ctx->arena, count * sizeof(tg3_animation_sampler));
            if (samplers) {
                for (i = 0; i < count; ++i) {
                    const tg3json_value *item = tg3json_array_get(samp_it, i);
                    tg3_str interp;
                    TINYGLTF3_MEMSET(&samplers[i], 0, sizeof(samplers[i]));
                    samplers[i].input = -1; samplers[i].output = -1;
                    tg3__parse_int(ctx, item, "input", &samplers[i].input, 1, "/animation/sampler");
                    tg3__parse_int(ctx, item, "output", &samplers[i].output, 1, "/animation/sampler");
                    interp.data = NULL; interp.len = 0;
                    tg3__parse_string(ctx, item, "interpolation", &interp, 0, "/animation/sampler");
                    samplers[i].interpolation = interp.len > 0 ? interp : tg3__arena_str(ctx->arena, "LINEAR", 6);
                    tg3__parse_extras_and_extensions(ctx, item, &samplers[i].ext);
                }
                anim->samplers = samplers;
                anim->samplers_count = (uint32_t)count;
            }
        }
    }
    tg3__parse_extras_and_extensions(ctx, o, &anim->ext);
    return 1;
}

static int tg3__parse_camera(tg3__parse_ctx *ctx, const tg3json_value *o, tg3_camera *cam) {
    const tg3json_value *it;
    TINYGLTF3_MEMSET(cam, 0, sizeof(*cam));
    tg3__parse_string(ctx, o, "name", &cam->name, 0, "/camera");
    tg3__parse_string(ctx, o, "type", &cam->type, 1, "/camera");
    if (cam->type.data && tg3_str_equals_cstr(cam->type, "perspective")) {
        it = tg3__json_get(o, "perspective");
        if (tg3__json_is_object(it)) {
            tg3__parse_double(ctx, it, "aspectRatio", &cam->perspective.aspect_ratio, 0, "/camera/perspective");
            tg3__parse_double(ctx, it, "yfov", &cam->perspective.yfov, 1, "/camera/perspective");
            tg3__parse_double(ctx, it, "zfar", &cam->perspective.zfar, 0, "/camera/perspective");
            tg3__parse_double(ctx, it, "znear", &cam->perspective.znear, 1, "/camera/perspective");
            tg3__parse_extras_and_extensions(ctx, it, &cam->perspective.ext);
        }
    } else if (cam->type.data && tg3_str_equals_cstr(cam->type, "orthographic")) {
        it = tg3__json_get(o, "orthographic");
        if (tg3__json_is_object(it)) {
            tg3__parse_double(ctx, it, "xmag", &cam->orthographic.xmag, 1, "/camera/orthographic");
            tg3__parse_double(ctx, it, "ymag", &cam->orthographic.ymag, 1, "/camera/orthographic");
            tg3__parse_double(ctx, it, "zfar", &cam->orthographic.zfar, 1, "/camera/orthographic");
            tg3__parse_double(ctx, it, "znear", &cam->orthographic.znear, 1, "/camera/orthographic");
            tg3__parse_extras_and_extensions(ctx, it, &cam->orthographic.ext);
        }
    }
    tg3__parse_extras_and_extensions(ctx, o, &cam->ext);
    return 1;
}

static int tg3__parse_scene(tg3__parse_ctx *ctx, const tg3json_value *o, tg3_scene *scene) {
    const tg3json_value *ext_it;
    TINYGLTF3_MEMSET(scene, 0, sizeof(*scene));
    tg3__parse_string(ctx, o, "name", &scene->name, 0, "/scene");
    tg3__parse_int_array(ctx, o, "nodes", &scene->nodes, &scene->nodes_count, 0, "/scene");
    ext_it = tg3__json_get(o, "extensions");
    if (tg3__json_is_object(ext_it)) {
        const tg3json_value *audio_it = tg3json_object_get(ext_it, "KHR_audio");
        if (tg3__json_is_object(audio_it)) {
            tg3__parse_int_array(ctx, audio_it, "emitters", &scene->audio_emitters, &scene->audio_emitters_count, 0, "/scene/extensions/KHR_audio");
        }
    }
    tg3__parse_extras_and_extensions(ctx, o, &scene->ext);
    return 1;
}

static int tg3__parse_light(tg3__parse_ctx *ctx, const tg3json_value *o, tg3_light *light) {
    const tg3json_value *spot_it;
    TINYGLTF3_MEMSET(light, 0, sizeof(*light));
    light->color[0] = 1.0; light->color[1] = 1.0; light->color[2] = 1.0;
    light->intensity = 1.0; light->spot.outer_cone_angle = 0.7853981634;
    tg3__parse_string(ctx, o, "name", &light->name, 0, "/light");
    tg3__parse_string(ctx, o, "type", &light->type, 1, "/light");
    tg3__parse_double(ctx, o, "intensity", &light->intensity, 0, "/light");
    tg3__parse_double(ctx, o, "range", &light->range, 0, "/light");
    tg3__parse_number_to_fixed(o, "color", light->color, 3);
    spot_it = tg3__json_get(o, "spot");
    if (tg3__json_is_object(spot_it)) {
        tg3__parse_double(ctx, spot_it, "innerConeAngle", &light->spot.inner_cone_angle, 0, "/light/spot");
        tg3__parse_double(ctx, spot_it, "outerConeAngle", &light->spot.outer_cone_angle, 0, "/light/spot");
        tg3__parse_extras_and_extensions(ctx, spot_it, &light->spot.ext);
    }
    tg3__parse_extras_and_extensions(ctx, o, &light->ext);
    return 1;
}

static int tg3__parse_audio_source(tg3__parse_ctx *ctx, const tg3json_value *o, tg3_audio_source *src) {
    TINYGLTF3_MEMSET(src, 0, sizeof(*src));
    src->buffer_view = -1;
    tg3__parse_string(ctx, o, "name", &src->name, 0, "/audioSource");
    tg3__parse_string(ctx, o, "uri", &src->uri, 0, "/audioSource");
    tg3__parse_int(ctx, o, "bufferView", &src->buffer_view, 0, "/audioSource");
    tg3__parse_string(ctx, o, "mimeType", &src->mime_type, 0, "/audioSource");
    tg3__parse_extras_and_extensions(ctx, o, &src->ext);
    return 1;
}

static int tg3__parse_file(tg3__parse_ctx *ctx, const tg3json_value *o, tg3_file *f) {
    TINYGLTF3_MEMSET(f, 0, sizeof(*f));
    tg3__parse_string(ctx, o, "uri", &f->uri, 0, "/files");
    tg3__parse_string(ctx, o, "mimeType", &f->mime_type, 0, "/files");
    tg3__parse_extras_and_extensions(ctx, o, &f->ext);
    return 1;
}

static int tg3__parse_audio_emitter(tg3__parse_ctx *ctx, const tg3json_value *o, tg3_audio_emitter *emitter) {
    const tg3json_value *pos_it;
    TINYGLTF3_MEMSET(emitter, 0, sizeof(*emitter));
    emitter->gain = 1.0; emitter->source = -1;
    emitter->positional.cone_inner_angle = 6.283185307179586;
    emitter->positional.cone_outer_angle = 6.283185307179586;
    emitter->positional.max_distance = 100.0; emitter->positional.ref_distance = 1.0; emitter->positional.rolloff_factor = 1.0;
    tg3__parse_string(ctx, o, "name", &emitter->name, 0, "/audioEmitter");
    tg3__parse_double(ctx, o, "gain", &emitter->gain, 0, "/audioEmitter");
    tg3__parse_bool(ctx, o, "loop", &emitter->loop, 0, "/audioEmitter");
    tg3__parse_bool(ctx, o, "playing", &emitter->playing, 0, "/audioEmitter");
    tg3__parse_string(ctx, o, "type", &emitter->type, 0, "/audioEmitter");
    tg3__parse_string(ctx, o, "distanceModel", &emitter->distance_model, 0, "/audioEmitter");
    tg3__parse_int(ctx, o, "source", &emitter->source, 0, "/audioEmitter");
    pos_it = tg3__json_get(o, "positional");
    if (tg3__json_is_object(pos_it)) {
        tg3__parse_double(ctx, pos_it, "coneInnerAngle", &emitter->positional.cone_inner_angle, 0, "/positional");
        tg3__parse_double(ctx, pos_it, "coneOuterAngle", &emitter->positional.cone_outer_angle, 0, "/positional");
        tg3__parse_double(ctx, pos_it, "coneOuterGain", &emitter->positional.cone_outer_gain, 0, "/positional");
        tg3__parse_double(ctx, pos_it, "maxDistance", &emitter->positional.max_distance, 0, "/positional");
        tg3__parse_double(ctx, pos_it, "refDistance", &emitter->positional.ref_distance, 0, "/positional");
        tg3__parse_double(ctx, pos_it, "rolloffFactor", &emitter->positional.rolloff_factor, 0, "/positional");
        tg3__parse_extras_and_extensions(ctx, pos_it, &emitter->positional.ext);
    }
    tg3__parse_extras_and_extensions(ctx, o, &emitter->ext);
    return 1;
}

#define TG3__STREAM_CB(cb_name, model_arr, model_cnt) \
    do { \
        if ((ctx)->opts.stream && (ctx)->opts.stream->cb_name) { \
            uint32_t _si; \
            for (_si = 0; _si < (model_cnt); ++_si) { \
                tg3_stream_action _sa = (ctx)->opts.stream->cb_name(&(model_arr)[_si], (int32_t)_si, (ctx)->opts.stream->user_data); \
                if (_sa == TG3_STREAM_ABORT) return TG3_ERR_STREAM_ABORTED; \
            } \
        } \
    } while (0)

#define TG3__PARSE_ARRAY_SIMPLE(ctx, json_doc, json_key, Type, model_field, count_field, parse_fn) \
    do { \
        const tg3json_value *_arr = tg3json_object_get((json_doc), (json_key)); \
        if (tg3__json_is_array(_arr)) { \
            size_t _count = tg3json_array_size(_arr); \
            if (_count > 0) { \
                size_t _i; \
                Type *_items = (Type *)tg3__arena_alloc((ctx)->arena, _count * sizeof(Type)); \
                if (_items) { \
                    for (_i = 0; _i < _count; ++_i) { \
                        const tg3json_value *_it = tg3json_array_get(_arr, _i); \
                        if (!tg3__json_is_object(_it)) { \
                            tg3__error_pushf((ctx)->errors, (ctx)->arena, TG3_SEVERITY_ERROR, TG3_ERR_JSON_TYPE_MISMATCH, (json_key), "Element %u must be an object", (unsigned)_i); \
                            continue; \
                        } \
                        parse_fn((ctx), _it, &_items[_i]); \
                    } \
                    (model_field) = _items; \
                    (count_field) = (uint32_t)_count; \
                } \
            } \
        } \
    } while (0)

#define TG3__PARSE_ARRAY_IDX(ctx, json_doc, json_key, Type, model_field, count_field, parse_fn) \
    do { \
        const tg3json_value *_arr = tg3json_object_get((json_doc), (json_key)); \
        if (tg3__json_is_array(_arr)) { \
            size_t _count = tg3json_array_size(_arr); \
            if (_count > 0) { \
                size_t _i; \
                Type *_items = (Type *)tg3__arena_alloc((ctx)->arena, _count * sizeof(Type)); \
                if (_items) { \
                    for (_i = 0; _i < _count; ++_i) { \
                        const tg3json_value *_it = tg3json_array_get(_arr, _i); \
                        if (!tg3__json_is_object(_it)) { \
                            tg3__error_pushf((ctx)->errors, (ctx)->arena, TG3_SEVERITY_ERROR, TG3_ERR_JSON_TYPE_MISMATCH, (json_key), "Element %u must be an object", (unsigned)_i); \
                            continue; \
                        } \
                        parse_fn((ctx), _it, &_items[_i], (int32_t)_i); \
                    } \
                    (model_field) = _items; \
                    (count_field) = (uint32_t)_count; \
                } \
            } \
        } \
    } while (0)

/* Post-parse index validation. Walks every int32_t index field populated from
 * JSON and rejects out-of-range values so naive consumers cannot dereference
 * attacker-controlled indices into model arrays. Caps reported errors so a
 * pathological input does not flood the error stack. Returns 1 on success. */
#define TG3__IDX_ERR_CAP 64
static int tg3__validate_indices(tg3__parse_ctx *ctx, const tg3_model *m) {
    uint32_t i, j;
    int errs = 0;
    /* Helper macros — push with format and bump error counter. Every call
     * site passes at least one variadic arg, so plain __VA_ARGS__ (C11) is
     * sufficient and avoids the GNU `, ##__VA_ARGS__` extension. */
    #define TG3__IDX_BAD(path_str, fmt, ...) do { \
        if (errs < TG3__IDX_ERR_CAP) { \
            tg3__error_pushf(ctx->errors, ctx->arena, TG3_SEVERITY_ERROR, \
                             TG3_ERR_INVALID_INDEX, (path_str), fmt, __VA_ARGS__); \
        } \
        ++errs; \
    } while (0)
    #define TG3__CHECK_REQ(idx, max, path_str, fmt, ...) do { \
        if ((idx) < 0 || (uint32_t)(idx) >= (max)) { \
            TG3__IDX_BAD(path_str, fmt, __VA_ARGS__); \
        } \
    } while (0)
    #define TG3__CHECK_OPT(idx, max, path_str, fmt, ...) do { \
        if ((idx) != -1 && ((idx) < 0 || (uint32_t)(idx) >= (max))) { \
            TG3__IDX_BAD(path_str, fmt, __VA_ARGS__); \
        } \
    } while (0)

    if (m->default_scene != -1) {
        TG3__CHECK_OPT(m->default_scene, m->scenes_count, "/scene",
                       "default scene %d out of range [0,%u)",
                       m->default_scene, m->scenes_count);
    }
    for (i = 0; i < m->buffer_views_count && errs < TG3__IDX_ERR_CAP; ++i) {
        TG3__CHECK_REQ(m->buffer_views[i].buffer, m->buffers_count,
                       "/bufferViews", "bufferViews[%u].buffer %d out of range [0,%u)",
                       i, m->buffer_views[i].buffer, m->buffers_count);
    }
    for (i = 0; i < m->accessors_count && errs < TG3__IDX_ERR_CAP; ++i) {
        const tg3_accessor *a = &m->accessors[i];
        TG3__CHECK_OPT(a->buffer_view, m->buffer_views_count, "/accessors",
                       "accessors[%u].bufferView %d out of range [0,%u)",
                       i, a->buffer_view, m->buffer_views_count);
        if (a->sparse.is_sparse) {
            TG3__CHECK_REQ(a->sparse.indices.buffer_view, m->buffer_views_count,
                           "/accessors", "accessors[%u].sparse.indices.bufferView %d out of range [0,%u)",
                           i, a->sparse.indices.buffer_view, m->buffer_views_count);
            TG3__CHECK_REQ(a->sparse.values.buffer_view, m->buffer_views_count,
                           "/accessors", "accessors[%u].sparse.values.bufferView %d out of range [0,%u)",
                           i, a->sparse.values.buffer_view, m->buffer_views_count);
        }
    }
    for (i = 0; i < m->meshes_count && errs < TG3__IDX_ERR_CAP; ++i) {
        const tg3_mesh *me = &m->meshes[i];
        for (j = 0; j < me->primitives_count && errs < TG3__IDX_ERR_CAP; ++j) {
            const tg3_primitive *p = &me->primitives[j];
            uint32_t ai;
            TG3__CHECK_OPT(p->indices, m->accessors_count, "/meshes",
                           "meshes[%u].primitives[%u].indices %d out of range [0,%u)",
                           i, j, p->indices, m->accessors_count);
            TG3__CHECK_OPT(p->material, m->materials_count, "/meshes",
                           "meshes[%u].primitives[%u].material %d out of range [0,%u)",
                           i, j, p->material, m->materials_count);
            for (ai = 0; ai < p->attributes_count && errs < TG3__IDX_ERR_CAP; ++ai) {
                TG3__CHECK_REQ(p->attributes[ai].value, m->accessors_count, "/meshes",
                               "meshes[%u].primitives[%u].attributes[%u] %d out of range [0,%u)",
                               i, j, ai, p->attributes[ai].value, m->accessors_count);
            }
            {
                uint32_t ti;
                for (ti = 0; ti < p->targets_count && errs < TG3__IDX_ERR_CAP; ++ti) {
                    uint32_t tk;
                    uint32_t tcount = p->target_attribute_counts ? p->target_attribute_counts[ti] : 0;
                    const tg3_str_int_pair *tarr = p->targets ? p->targets[ti] : NULL;
                    if (!tarr) continue;
                    for (tk = 0; tk < tcount && errs < TG3__IDX_ERR_CAP; ++tk) {
                        TG3__CHECK_REQ(tarr[tk].value, m->accessors_count, "/meshes",
                                       "meshes[%u].primitives[%u].targets[%u][%u] %d out of range [0,%u)",
                                       i, j, ti, tk, tarr[tk].value, m->accessors_count);
                    }
                }
            }
        }
    }
    for (i = 0; i < m->nodes_count && errs < TG3__IDX_ERR_CAP; ++i) {
        const tg3_node *n = &m->nodes[i];
        uint32_t k;
        TG3__CHECK_OPT(n->mesh,   m->meshes_count,   "/nodes", "nodes[%u].mesh %d out of range [0,%u)",   i, n->mesh,   m->meshes_count);
        TG3__CHECK_OPT(n->skin,   m->skins_count,    "/nodes", "nodes[%u].skin %d out of range [0,%u)",   i, n->skin,   m->skins_count);
        TG3__CHECK_OPT(n->camera, m->cameras_count,  "/nodes", "nodes[%u].camera %d out of range [0,%u)", i, n->camera, m->cameras_count);
        TG3__CHECK_OPT(n->light,  m->lights_count,   "/nodes", "nodes[%u].light %d out of range [0,%u)",  i, n->light,  m->lights_count);
        for (k = 0; k < n->children_count && errs < TG3__IDX_ERR_CAP; ++k) {
            TG3__CHECK_REQ(n->children[k], m->nodes_count, "/nodes",
                           "nodes[%u].children[%u] %d out of range [0,%u)",
                           i, k, n->children[k], m->nodes_count);
        }
    }
    for (i = 0; i < m->textures_count && errs < TG3__IDX_ERR_CAP; ++i) {
        TG3__CHECK_OPT(m->textures[i].source,  m->images_count,   "/textures",
                       "textures[%u].source %d out of range [0,%u)",  i, m->textures[i].source,  m->images_count);
        TG3__CHECK_OPT(m->textures[i].sampler, m->samplers_count, "/textures",
                       "textures[%u].sampler %d out of range [0,%u)", i, m->textures[i].sampler, m->samplers_count);
    }
    for (i = 0; i < m->images_count && errs < TG3__IDX_ERR_CAP; ++i) {
        TG3__CHECK_OPT(m->images[i].buffer_view, m->buffer_views_count, "/images",
                       "images[%u].bufferView %d out of range [0,%u)",
                       i, m->images[i].buffer_view, m->buffer_views_count);
    }
    for (i = 0; i < m->skins_count && errs < TG3__IDX_ERR_CAP; ++i) {
        const tg3_skin *s = &m->skins[i];
        uint32_t k;
        TG3__CHECK_OPT(s->inverse_bind_matrices, m->accessors_count, "/skins",
                       "skins[%u].inverseBindMatrices %d out of range [0,%u)",
                       i, s->inverse_bind_matrices, m->accessors_count);
        TG3__CHECK_OPT(s->skeleton, m->nodes_count, "/skins",
                       "skins[%u].skeleton %d out of range [0,%u)",
                       i, s->skeleton, m->nodes_count);
        for (k = 0; k < s->joints_count && errs < TG3__IDX_ERR_CAP; ++k) {
            TG3__CHECK_REQ(s->joints[k], m->nodes_count, "/skins",
                           "skins[%u].joints[%u] %d out of range [0,%u)",
                           i, k, s->joints[k], m->nodes_count);
        }
    }
    for (i = 0; i < m->animations_count && errs < TG3__IDX_ERR_CAP; ++i) {
        const tg3_animation *an = &m->animations[i];
        uint32_t k;
        for (k = 0; k < an->channels_count && errs < TG3__IDX_ERR_CAP; ++k) {
            TG3__CHECK_REQ(an->channels[k].sampler, an->samplers_count, "/animations",
                           "animations[%u].channels[%u].sampler %d out of range [0,%u)",
                           i, k, an->channels[k].sampler, an->samplers_count);
            TG3__CHECK_OPT(an->channels[k].target.node, m->nodes_count, "/animations",
                           "animations[%u].channels[%u].target.node %d out of range [0,%u)",
                           i, k, an->channels[k].target.node, m->nodes_count);
        }
        for (k = 0; k < an->samplers_count && errs < TG3__IDX_ERR_CAP; ++k) {
            TG3__CHECK_REQ(an->samplers[k].input,  m->accessors_count, "/animations",
                           "animations[%u].samplers[%u].input %d out of range [0,%u)",
                           i, k, an->samplers[k].input,  m->accessors_count);
            TG3__CHECK_REQ(an->samplers[k].output, m->accessors_count, "/animations",
                           "animations[%u].samplers[%u].output %d out of range [0,%u)",
                           i, k, an->samplers[k].output, m->accessors_count);
        }
    }
    for (i = 0; i < m->scenes_count && errs < TG3__IDX_ERR_CAP; ++i) {
        uint32_t k;
        const tg3_scene *s = &m->scenes[i];
        for (k = 0; k < s->nodes_count && errs < TG3__IDX_ERR_CAP; ++k) {
            TG3__CHECK_REQ(s->nodes[k], m->nodes_count, "/scenes",
                           "scenes[%u].nodes[%u] %d out of range [0,%u)",
                           i, k, s->nodes[k], m->nodes_count);
        }
        for (k = 0; k < s->audio_emitters_count && errs < TG3__IDX_ERR_CAP; ++k) {
            TG3__CHECK_REQ(s->audio_emitters[k], m->audio_emitters_count, "/scenes",
                           "scenes[%u].audio_emitters[%u] %d out of range [0,%u)",
                           i, k, s->audio_emitters[k], m->audio_emitters_count);
        }
    }
    /* Extension index fields (KHR_audio, MSFT_lod). */
    for (i = 0; i < m->nodes_count && errs < TG3__IDX_ERR_CAP; ++i) {
        const tg3_node *n = &m->nodes[i];
        uint32_t k;
        TG3__CHECK_OPT(n->emitter, m->audio_emitters_count, "/nodes",
                       "nodes[%u].emitter %d out of range [0,%u)",
                       i, n->emitter, m->audio_emitters_count);
        for (k = 0; k < n->lods_count && errs < TG3__IDX_ERR_CAP; ++k) {
            TG3__CHECK_REQ(n->lods[k], m->nodes_count, "/nodes",
                           "nodes[%u].lods[%u] %d out of range [0,%u)",
                           i, k, n->lods[k], m->nodes_count);
        }
    }
    for (i = 0; i < m->materials_count && errs < TG3__IDX_ERR_CAP; ++i) {
        const tg3_material *mat = &m->materials[i];
        uint32_t k;
        TG3__CHECK_OPT(mat->pbr_metallic_roughness.base_color_texture.index, m->textures_count, "/materials",
                       "materials[%u].baseColorTexture.index %d out of range [0,%u)",
                       i, mat->pbr_metallic_roughness.base_color_texture.index, m->textures_count);
        TG3__CHECK_OPT(mat->pbr_metallic_roughness.metallic_roughness_texture.index, m->textures_count, "/materials",
                       "materials[%u].metallicRoughnessTexture.index %d out of range [0,%u)",
                       i, mat->pbr_metallic_roughness.metallic_roughness_texture.index, m->textures_count);
        TG3__CHECK_OPT(mat->normal_texture.index, m->textures_count, "/materials",
                       "materials[%u].normalTexture.index %d out of range [0,%u)",
                       i, mat->normal_texture.index, m->textures_count);
        TG3__CHECK_OPT(mat->occlusion_texture.index, m->textures_count, "/materials",
                       "materials[%u].occlusionTexture.index %d out of range [0,%u)",
                       i, mat->occlusion_texture.index, m->textures_count);
        TG3__CHECK_OPT(mat->emissive_texture.index, m->textures_count, "/materials",
                       "materials[%u].emissiveTexture.index %d out of range [0,%u)",
                       i, mat->emissive_texture.index, m->textures_count);
        for (k = 0; k < mat->lods_count && errs < TG3__IDX_ERR_CAP; ++k) {
            TG3__CHECK_REQ(mat->lods[k], m->materials_count, "/materials",
                           "materials[%u].lods[%u] %d out of range [0,%u)",
                           i, k, mat->lods[k], m->materials_count);
        }
    }
    for (i = 0; i < m->audio_sources_count && errs < TG3__IDX_ERR_CAP; ++i) {
        TG3__CHECK_OPT(m->audio_sources[i].buffer_view, m->buffer_views_count,
                       "/extensions/KHR_audio/sources",
                       "audio_sources[%u].bufferView %d out of range [0,%u)",
                       i, m->audio_sources[i].buffer_view, m->buffer_views_count);
    }
    for (i = 0; i < m->audio_emitters_count && errs < TG3__IDX_ERR_CAP; ++i) {
        TG3__CHECK_OPT(m->audio_emitters[i].source, m->audio_sources_count,
                       "/extensions/KHR_audio/emitters",
                       "audio_emitters[%u].source %d out of range [0,%u)",
                       i, m->audio_emitters[i].source, m->audio_sources_count);
    }
    for (i = 0; i < m->thumbnails_count && errs < TG3__IDX_ERR_CAP; ++i) {
        TG3__CHECK_REQ(m->thumbnails[i], m->images_count, "/thumbnails",
                       "thumbnails[%u] %d out of range [0,%u)",
                       i, m->thumbnails[i], m->images_count);
    }

    #undef TG3__CHECK_OPT
    #undef TG3__CHECK_REQ
    #undef TG3__IDX_BAD
    return errs == 0;
}

static int tg3__valid_accessor_component_type(int32_t component_type) {
    switch (component_type) {
        case TG3_COMPONENT_TYPE_BYTE:
        case TG3_COMPONENT_TYPE_UNSIGNED_BYTE:
        case TG3_COMPONENT_TYPE_SHORT:
        case TG3_COMPONENT_TYPE_UNSIGNED_SHORT:
        case TG3_COMPONENT_TYPE_UNSIGNED_INT:
        case TG3_COMPONENT_TYPE_FLOAT:
            return 1;
        default:
            return 0;
    }
}

static int tg3__valid_sparse_index_component_type(int32_t component_type) {
    return component_type == TG3_COMPONENT_TYPE_UNSIGNED_BYTE ||
           component_type == TG3_COMPONENT_TYPE_UNSIGNED_SHORT ||
           component_type == TG3_COMPONENT_TYPE_UNSIGNED_INT;
}

static int tg3__validate_range_in_buffer_view(tg3__parse_ctx *ctx,
                                              const tg3_buffer_view *bv,
                                              uint64_t byte_offset,
                                              uint64_t byte_length,
                                              const char *what) {
    uint64_t end;
    int overflow = tg3__u64_add_overflow(byte_offset, byte_length, &end);
    if (overflow || end > bv->byte_length) {
        tg3__error_pushf(ctx->errors, ctx->arena, TG3_SEVERITY_ERROR,
                         TG3_ERR_INVALID_ACCESSOR, "/accessors",
                         "%s byte range [%llu,%llu) exceeds bufferView length %llu",
                         what,
                         (unsigned long long)byte_offset,
                         (unsigned long long)(overflow ? UINT64_MAX : end),
                         (unsigned long long)bv->byte_length);
        return 0;
    }
    return 1;
}

static int tg3__validate_resources(tg3__parse_ctx *ctx, const tg3_model *m) {
    uint32_t i;
    int ok = 1;

    for (i = 0; i < m->buffers_count; ++i) {
        const tg3_buffer *b = &m->buffers[i];
        if (b->data.count > 0 && b->byte_length > b->data.count) {
            tg3__error_pushf(ctx->errors, ctx->arena, TG3_SEVERITY_ERROR,
                             TG3_ERR_BUFFER_SIZE_MISMATCH, "/buffers",
                             "buffers[%u].byteLength %llu exceeds loaded data size %llu",
                             i, (unsigned long long)b->byte_length,
                             (unsigned long long)b->data.count);
            ok = 0;
        }
    }

    for (i = 0; i < m->buffer_views_count; ++i) {
        const tg3_buffer_view *bv = &m->buffer_views[i];
        const tg3_buffer *b;
        uint64_t buffer_size;
        uint64_t end;
        if (bv->buffer < 0 || (uint32_t)bv->buffer >= m->buffers_count) {
            continue;
        }
        b = &m->buffers[bv->buffer];
        buffer_size = b->byte_length ? b->byte_length : b->data.count;
        if (tg3__u64_add_overflow(bv->byte_offset, bv->byte_length, &end) ||
            end > buffer_size) {
            tg3__error_pushf(ctx->errors, ctx->arena, TG3_SEVERITY_ERROR,
                             TG3_ERR_INVALID_BUFFER_VIEW, "/bufferViews",
                             "bufferViews[%u] byte range exceeds buffers[%d].byteLength",
                             i, bv->buffer);
            ok = 0;
        }
    }

    for (i = 0; i < m->accessors_count; ++i) {
        const tg3_accessor *a = &m->accessors[i];
        int32_t comp_size;
        int32_t num_comp;
        uint64_t elem_size;
        if (!tg3__valid_accessor_component_type(a->component_type)) {
            tg3__error_pushf(ctx->errors, ctx->arena, TG3_SEVERITY_ERROR,
                             TG3_ERR_INVALID_ACCESSOR, "/accessors",
                             "accessors[%u].componentType %d is invalid",
                             i, a->component_type);
            ok = 0;
            continue;
        }
        comp_size = tg3_component_size(a->component_type);
        num_comp = tg3_num_components(a->type);
        if (comp_size <= 0 || num_comp <= 0) {
            tg3__error_pushf(ctx->errors, ctx->arena, TG3_SEVERITY_ERROR,
                             TG3_ERR_INVALID_ACCESSOR, "/accessors",
                             "accessors[%u].type %d is invalid", i, a->type);
            ok = 0;
            continue;
        }
        if (tg3__u64_mul_overflow((uint64_t)comp_size, (uint64_t)num_comp, &elem_size)) {
            tg3__error_pushf(ctx->errors, ctx->arena, TG3_SEVERITY_ERROR,
                             TG3_ERR_INVALID_ACCESSOR, "/accessors",
                             "accessors[%u] element size overflows", i);
            ok = 0;
            continue;
        }
        if (a->buffer_view >= 0 && (uint32_t)a->buffer_view < m->buffer_views_count) {
            const tg3_buffer_view *bv = &m->buffer_views[a->buffer_view];
            uint64_t stride = bv->byte_stride ? (uint64_t)bv->byte_stride : elem_size;
            uint64_t last_offset = 0;
            uint64_t span = 0;
            if (stride < elem_size ||
                (a->count > 0 &&
                 (tg3__u64_mul_overflow(a->count - 1u, stride, &last_offset) ||
                  tg3__u64_add_overflow(last_offset, elem_size, &span)))) {
                tg3__error_pushf(ctx->errors, ctx->arena, TG3_SEVERITY_ERROR,
                                 TG3_ERR_INVALID_ACCESSOR, "/accessors",
                                 "accessors[%u] byte stride/count overflows", i);
                ok = 0;
            } else if (!tg3__validate_range_in_buffer_view(ctx, bv, a->byte_offset,
                                                           a->count > 0 ? span : 0,
                                                           "accessor")) {
                ok = 0;
            }
        }
        if (a->sparse.is_sparse) {
            uint64_t sparse_count;
            if (a->sparse.count < 0 || (uint64_t)a->sparse.count > a->count) {
                tg3__error_pushf(ctx->errors, ctx->arena, TG3_SEVERITY_ERROR,
                                 TG3_ERR_INVALID_ACCESSOR, "/accessors",
                                 "accessors[%u].sparse.count %d is invalid",
                                 i, a->sparse.count);
                ok = 0;
                continue;
            }
            sparse_count = (uint64_t)a->sparse.count;
            if (!tg3__valid_sparse_index_component_type(a->sparse.indices.component_type)) {
                tg3__error_pushf(ctx->errors, ctx->arena, TG3_SEVERITY_ERROR,
                                 TG3_ERR_INVALID_ACCESSOR, "/accessors",
                                 "accessors[%u].sparse.indices.componentType %d is invalid",
                                 i, a->sparse.indices.component_type);
                ok = 0;
            }
            if (a->sparse.indices.buffer_view >= 0 &&
                (uint32_t)a->sparse.indices.buffer_view < m->buffer_views_count) {
                const tg3_buffer_view *bv = &m->buffer_views[a->sparse.indices.buffer_view];
                uint64_t bytes = 0;
                int32_t idx_size_i = tg3_component_size(a->sparse.indices.component_type);
                if (idx_size_i <= 0 ||
                    tg3__u64_mul_overflow(sparse_count, (uint64_t)idx_size_i, &bytes) ||
                    !tg3__validate_range_in_buffer_view(ctx, bv, a->sparse.indices.byte_offset,
                                                        bytes, "sparse indices")) {
                    ok = 0;
                }
            }
            if (a->sparse.values.buffer_view >= 0 &&
                (uint32_t)a->sparse.values.buffer_view < m->buffer_views_count) {
                const tg3_buffer_view *bv = &m->buffer_views[a->sparse.values.buffer_view];
                uint64_t bytes = 0;
                if (tg3__u64_mul_overflow(sparse_count, elem_size, &bytes) ||
                    !tg3__validate_range_in_buffer_view(ctx, bv, a->sparse.values.byte_offset,
                                                        bytes, "sparse values")) {
                    ok = 0;
                }
            }
        }
    }

    return ok;
}

/* ---- Verified core: spec-conformance rules ---------------------------------
 * Each tg3__spec_*_mask function is pure and returns a bitmask of violated
 * rules for one object. The bit assignments and predicates are mirrored
 * one-to-one by formal/GlTF/Validate.lean (GlTF.Validate.*Mask); keep the two
 * in sync. Floating-point comparisons are IEEE-754 comparisons (NaN fails
 * every range check). */
#define TG3__R_BUFFER_LENGTH        (1u << 0)

#define TG3__R_BV_LENGTH            (1u << 0)
#define TG3__R_BV_STRIDE            (1u << 1)
#define TG3__R_BV_TARGET            (1u << 2)

#define TG3__R_ACC_COUNT            (1u << 0)
#define TG3__R_ACC_MINMAX           (1u << 1)
#define TG3__R_ACC_ALIGN            (1u << 2)
#define TG3__R_ACC_NORMALIZED       (1u << 3)
#define TG3__R_ACC_SPARSE_COUNT     (1u << 4)

#define TG3__R_MESH_NO_PRIMITIVES   (1u << 0)
#define TG3__R_MESH_MODE            (1u << 1)

#define TG3__R_MAT_ALPHA_MODE       (1u << 0)
#define TG3__R_MAT_ALPHA_CUTOFF     (1u << 1)
#define TG3__R_MAT_FACTOR_RANGE     (1u << 2)
#define TG3__R_MAT_TEXCOORD         (1u << 3)

#define TG3__R_CAM_TYPE             (1u << 0)
#define TG3__R_CAM_PARAMS           (1u << 1)

#define TG3__R_SAMPLER_MAG          (1u << 0)
#define TG3__R_SAMPLER_MIN          (1u << 1)
#define TG3__R_SAMPLER_WRAP         (1u << 2)

#define TG3__R_SKIN_NO_JOINTS       (1u << 0)

#define TG3__R_LIGHT_TYPE           (1u << 0)
#define TG3__R_LIGHT_RANGE          (1u << 1)

#define TG3__R_ANIM_NO_CHANNELS     (1u << 0)
#define TG3__R_ANIM_NO_SAMPLERS     (1u << 1)
#define TG3__R_ANIM_PATH            (1u << 2)
#define TG3__R_ANIM_INTERPOLATION   (1u << 3)

#define TG3__R_MODEL_EXT_REQUIRED   (1u << 0)

static int tg3__unit_interval(double x) { return x >= 0.0 && x <= 1.0; }

static uint32_t tg3__spec_buffer_mask(const tg3_buffer *b) {
    uint32_t r = 0;
    if (b->byte_length < 1u) r |= TG3__R_BUFFER_LENGTH;
    return r;
}

static uint32_t tg3__spec_buffer_view_mask(const tg3_buffer_view *bv) {
    uint32_t r = 0;
    if (bv->byte_length < 1u) r |= TG3__R_BV_LENGTH;
    if (bv->byte_stride != 0u &&
        (bv->byte_stride < 4u || bv->byte_stride > 252u || (bv->byte_stride & 3u) != 0u)) {
        r |= TG3__R_BV_STRIDE;
    }
    if (bv->target != 0 && bv->target != TG3_TARGET_ARRAY_BUFFER &&
        bv->target != TG3_TARGET_ELEMENT_ARRAY_BUFFER) {
        r |= TG3__R_BV_TARGET;
    }
    return r;
}

static uint32_t tg3__spec_accessor_mask(const tg3_accessor *a) {
    uint32_t r = 0;
    int32_t nc = tg3_num_components(a->type);
    int32_t cs = tg3_component_size(a->component_type);
    if (a->count < 1u) r |= TG3__R_ACC_COUNT;
    if ((a->min_values_count != 0u && (nc < 0 || a->min_values_count != (uint32_t)nc)) ||
        (a->max_values_count != 0u && (nc < 0 || a->max_values_count != (uint32_t)nc))) {
        r |= TG3__R_ACC_MINMAX;
    }
    if (cs > 0 && (a->byte_offset % (uint64_t)cs) != 0u) r |= TG3__R_ACC_ALIGN;
    if (a->normalized && (a->component_type == TG3_COMPONENT_TYPE_FLOAT ||
                          a->component_type == TG3_COMPONENT_TYPE_UNSIGNED_INT)) {
        r |= TG3__R_ACC_NORMALIZED;
    }
    if (a->sparse.is_sparse && a->sparse.count < 1) r |= TG3__R_ACC_SPARSE_COUNT;
    return r;
}

static uint32_t tg3__spec_mesh_mask(const tg3_mesh *me) {
    uint32_t r = 0;
    uint32_t j;
    if (me->primitives_count == 0u) r |= TG3__R_MESH_NO_PRIMITIVES;
    for (j = 0; j < me->primitives_count; ++j) {
        int32_t mode = me->primitives[j].mode;
        if (mode != -1 && (mode < 0 || mode > 6)) r |= TG3__R_MESH_MODE;
    }
    return r;
}

static uint32_t tg3__spec_material_mask(const tg3_material *m) {
    uint32_t r = 0;
    uint32_t k;
    const tg3_pbr_metallic_roughness *pbr = &m->pbr_metallic_roughness;
    if (m->alpha_mode.len != 0u &&
        !tg3__str_eq_cstr(&m->alpha_mode, "OPAQUE") &&
        !tg3__str_eq_cstr(&m->alpha_mode, "MASK") &&
        !tg3__str_eq_cstr(&m->alpha_mode, "BLEND")) {
        r |= TG3__R_MAT_ALPHA_MODE;
    }
    if (!(m->alpha_cutoff >= 0.0)) r |= TG3__R_MAT_ALPHA_CUTOFF;
    for (k = 0; k < 4u; ++k) {
        if (!tg3__unit_interval(pbr->base_color_factor[k])) r |= TG3__R_MAT_FACTOR_RANGE;
    }
    for (k = 0; k < 3u; ++k) {
        if (!tg3__unit_interval(m->emissive_factor[k])) r |= TG3__R_MAT_FACTOR_RANGE;
    }
    if (!tg3__unit_interval(pbr->metallic_factor) ||
        !tg3__unit_interval(pbr->roughness_factor) ||
        !tg3__unit_interval(m->occlusion_texture.strength)) {
        r |= TG3__R_MAT_FACTOR_RANGE;
    }
    if (pbr->base_color_texture.tex_coord < 0 ||
        pbr->metallic_roughness_texture.tex_coord < 0 ||
        m->normal_texture.tex_coord < 0 ||
        m->occlusion_texture.tex_coord < 0 ||
        m->emissive_texture.tex_coord < 0) {
        r |= TG3__R_MAT_TEXCOORD;
    }
    return r;
}

static uint32_t tg3__spec_camera_mask(const tg3_camera *c) {
    uint32_t r = 0;
    if (tg3__str_eq_cstr(&c->type, "perspective")) {
        const tg3_perspective_camera *p = &c->perspective;
        if (!(p->yfov > 0.0) || !(p->znear > 0.0) ||
            !(p->zfar == 0.0 || p->zfar > p->znear) || !(p->aspect_ratio >= 0.0)) {
            r |= TG3__R_CAM_PARAMS;
        }
    } else if (tg3__str_eq_cstr(&c->type, "orthographic")) {
        const tg3_orthographic_camera *o = &c->orthographic;
        if (!(o->xmag != 0.0) || !(o->ymag != 0.0) || !(o->znear >= 0.0) ||
            !(o->zfar > o->znear)) {
            r |= TG3__R_CAM_PARAMS;
        }
    } else {
        r |= TG3__R_CAM_TYPE;
    }
    return r;
}

static uint32_t tg3__spec_sampler_mask(const tg3_sampler *s) {
    uint32_t r = 0;
    if (s->mag_filter != -1 && s->mag_filter != TG3_TEXTURE_FILTER_NEAREST &&
        s->mag_filter != TG3_TEXTURE_FILTER_LINEAR) {
        r |= TG3__R_SAMPLER_MAG;
    }
    if (s->min_filter != -1 &&
        (s->min_filter < TG3_TEXTURE_FILTER_NEAREST ||
         (s->min_filter > TG3_TEXTURE_FILTER_LINEAR &&
          s->min_filter < TG3_TEXTURE_FILTER_NEAREST_MIPMAP_NEAREST) ||
         s->min_filter > TG3_TEXTURE_FILTER_LINEAR_MIPMAP_LINEAR)) {
        r |= TG3__R_SAMPLER_MIN;
    }
    if ((s->wrap_s != TG3_TEXTURE_WRAP_REPEAT && s->wrap_s != TG3_TEXTURE_WRAP_CLAMP_TO_EDGE &&
         s->wrap_s != TG3_TEXTURE_WRAP_MIRRORED_REPEAT) ||
        (s->wrap_t != TG3_TEXTURE_WRAP_REPEAT && s->wrap_t != TG3_TEXTURE_WRAP_CLAMP_TO_EDGE &&
         s->wrap_t != TG3_TEXTURE_WRAP_MIRRORED_REPEAT)) {
        r |= TG3__R_SAMPLER_WRAP;
    }
    return r;
}

static uint32_t tg3__spec_skin_mask(const tg3_skin *s) {
    return s->joints_count == 0u ? TG3__R_SKIN_NO_JOINTS : 0u;
}

static uint32_t tg3__spec_light_mask(const tg3_light *l) {
    uint32_t r = 0;
    if (!tg3__str_eq_cstr(&l->type, "directional") &&
        !tg3__str_eq_cstr(&l->type, "point") &&
        !tg3__str_eq_cstr(&l->type, "spot")) {
        r |= TG3__R_LIGHT_TYPE;
    }
    if (!(l->range >= 0.0)) r |= TG3__R_LIGHT_RANGE;
    return r;
}

static uint32_t tg3__spec_animation_mask(const tg3_animation *an) {
    uint32_t r = 0;
    uint32_t k;
    if (an->channels_count == 0u) r |= TG3__R_ANIM_NO_CHANNELS;
    if (an->samplers_count == 0u) r |= TG3__R_ANIM_NO_SAMPLERS;
    for (k = 0; k < an->channels_count; ++k) {
        const tg3_str *p = &an->channels[k].target.path;
        if (!tg3__str_eq_cstr(p, "translation") && !tg3__str_eq_cstr(p, "rotation") &&
            !tg3__str_eq_cstr(p, "scale") && !tg3__str_eq_cstr(p, "weights") &&
            !tg3__str_eq_cstr(p, "pointer")) {
            r |= TG3__R_ANIM_PATH;
        }
    }
    for (k = 0; k < an->samplers_count; ++k) {
        const tg3_str *ip = &an->samplers[k].interpolation;
        if (ip->len != 0u && !tg3__str_eq_cstr(ip, "LINEAR") &&
            !tg3__str_eq_cstr(ip, "STEP") && !tg3__str_eq_cstr(ip, "CUBICSPLINE")) {
            r |= TG3__R_ANIM_INTERPOLATION;
        }
    }
    return r;
}

static uint32_t tg3__spec_model_mask(const tg3_model *m) {
    uint32_t r = 0;
    uint32_t i, j;
    for (i = 0; i < m->extensions_required_count; ++i) {
        int found = 0;
        for (j = 0; j < m->extensions_used_count && !found; ++j) {
            if (tg3__str_eq(&m->extensions_required[i], &m->extensions_used[j])) found = 1;
        }
        if (!found) r |= TG3__R_MODEL_EXT_REQUIRED;
    }
    return r;
}

typedef struct tg3__rule_msg {
    uint32_t    bit;
    const char *msg;
} tg3__rule_msg;

static const tg3__rule_msg tg3__msgs_buffer[] = {
    { TG3__R_BUFFER_LENGTH, "byteLength must be >= 1" }, { 0, NULL } };
static const tg3__rule_msg tg3__msgs_bv[] = {
    { TG3__R_BV_LENGTH, "byteLength must be >= 1" },
    { TG3__R_BV_STRIDE, "byteStride must be a multiple of 4 in [4,252]" },
    { TG3__R_BV_TARGET, "target must be 34962 or 34963" }, { 0, NULL } };
static const tg3__rule_msg tg3__msgs_acc[] = {
    { TG3__R_ACC_COUNT, "count must be >= 1" },
    { TG3__R_ACC_MINMAX, "min/max must have one entry per component" },
    { TG3__R_ACC_ALIGN, "byteOffset must be a multiple of the component size" },
    { TG3__R_ACC_NORMALIZED, "normalized must be false for FLOAT and UNSIGNED_INT" },
    { TG3__R_ACC_SPARSE_COUNT, "sparse.count must be >= 1" }, { 0, NULL } };
static const tg3__rule_msg tg3__msgs_mesh[] = {
    { TG3__R_MESH_NO_PRIMITIVES, "primitives must not be empty" },
    { TG3__R_MESH_MODE, "primitive mode must be in [0,6]" }, { 0, NULL } };
static const tg3__rule_msg tg3__msgs_mat[] = {
    { TG3__R_MAT_ALPHA_MODE, "alphaMode must be OPAQUE, MASK or BLEND" },
    { TG3__R_MAT_ALPHA_CUTOFF, "alphaCutoff must be >= 0" },
    { TG3__R_MAT_FACTOR_RANGE, "color/metallic/roughness/strength factors must be in [0,1]" },
    { TG3__R_MAT_TEXCOORD, "texCoord must be >= 0" }, { 0, NULL } };
static const tg3__rule_msg tg3__msgs_cam[] = {
    { TG3__R_CAM_TYPE, "type must be perspective or orthographic" },
    { TG3__R_CAM_PARAMS, "projection parameters out of range" }, { 0, NULL } };
static const tg3__rule_msg tg3__msgs_sampler[] = {
    { TG3__R_SAMPLER_MAG, "magFilter must be 9728 or 9729" },
    { TG3__R_SAMPLER_MIN, "minFilter must be one of 9728,9729,9984..9987" },
    { TG3__R_SAMPLER_WRAP, "wrapS/wrapT must be 33071, 33648 or 10497" }, { 0, NULL } };
static const tg3__rule_msg tg3__msgs_skin[] = {
    { TG3__R_SKIN_NO_JOINTS, "joints must not be empty" }, { 0, NULL } };
static const tg3__rule_msg tg3__msgs_light[] = {
    { TG3__R_LIGHT_TYPE, "type must be directional, point or spot" },
    { TG3__R_LIGHT_RANGE, "range must be >= 0" }, { 0, NULL } };
static const tg3__rule_msg tg3__msgs_anim[] = {
    { TG3__R_ANIM_NO_CHANNELS, "channels must not be empty" },
    { TG3__R_ANIM_NO_SAMPLERS, "samplers must not be empty" },
    { TG3__R_ANIM_PATH, "channel target.path is invalid" },
    { TG3__R_ANIM_INTERPOLATION, "sampler interpolation must be LINEAR, STEP or CUBICSPLINE" },
    { 0, NULL } };
static const tg3__rule_msg tg3__msgs_model[] = {
    { TG3__R_MODEL_EXT_REQUIRED, "every extensionsRequired entry must be in extensionsUsed" },
    { 0, NULL } };

#define TG3__SPEC_REPORT_CAP 64

typedef struct tg3__spec_reporter {
    tg3__parse_ctx *ctx;
    tg3_severity    sev;
    uint32_t        reported;
    uint32_t        violations;
} tg3__spec_reporter;

static void tg3__spec_report(tg3__spec_reporter *rep, uint32_t mask,
                             const tg3__rule_msg *msgs, const char *path,
                             const char *what, uint32_t index) {
    uint32_t k;
    if (!mask) return;
    for (k = 0; msgs[k].msg; ++k) {
        if (!(mask & msgs[k].bit)) continue;
        ++rep->violations;
        if (rep->reported < TG3__SPEC_REPORT_CAP) {
            ++rep->reported;
            tg3__error_pushf(rep->ctx->errors, rep->ctx->arena, rep->sev,
                             TG3_ERR_INVALID_VALUE, path, "%s[%u]: %s",
                             what, (unsigned)index, msgs[k].msg);
        }
    }
}

/* Returns the number of spec-rule violations. They are pushed as warnings
 * (TG3_PERMISSIVE) or errors (TG3_STRICT). */
static uint32_t tg3__validate_spec(tg3__parse_ctx *ctx, const tg3_model *m) {
    tg3__spec_reporter rep;
    uint32_t i;
    rep.ctx = ctx;
    rep.sev = ctx->opts.strictness == TG3_STRICT ? TG3_SEVERITY_ERROR : TG3_SEVERITY_WARNING;
    rep.reported = 0;
    rep.violations = 0;
    tg3__spec_report(&rep, tg3__spec_model_mask(m), tg3__msgs_model, "/", "model", 0);
    for (i = 0; i < m->buffers_count; ++i)
        tg3__spec_report(&rep, tg3__spec_buffer_mask(&m->buffers[i]), tg3__msgs_buffer, "/buffers", "buffers", i);
    for (i = 0; i < m->buffer_views_count; ++i)
        tg3__spec_report(&rep, tg3__spec_buffer_view_mask(&m->buffer_views[i]), tg3__msgs_bv, "/bufferViews", "bufferViews", i);
    for (i = 0; i < m->accessors_count; ++i)
        tg3__spec_report(&rep, tg3__spec_accessor_mask(&m->accessors[i]), tg3__msgs_acc, "/accessors", "accessors", i);
    for (i = 0; i < m->meshes_count; ++i)
        tg3__spec_report(&rep, tg3__spec_mesh_mask(&m->meshes[i]), tg3__msgs_mesh, "/meshes", "meshes", i);
    for (i = 0; i < m->materials_count; ++i)
        tg3__spec_report(&rep, tg3__spec_material_mask(&m->materials[i]), tg3__msgs_mat, "/materials", "materials", i);
    for (i = 0; i < m->cameras_count; ++i)
        tg3__spec_report(&rep, tg3__spec_camera_mask(&m->cameras[i]), tg3__msgs_cam, "/cameras", "cameras", i);
    for (i = 0; i < m->samplers_count; ++i)
        tg3__spec_report(&rep, tg3__spec_sampler_mask(&m->samplers[i]), tg3__msgs_sampler, "/samplers", "samplers", i);
    for (i = 0; i < m->skins_count; ++i)
        tg3__spec_report(&rep, tg3__spec_skin_mask(&m->skins[i]), tg3__msgs_skin, "/skins", "skins", i);
    for (i = 0; i < m->lights_count; ++i)
        tg3__spec_report(&rep, tg3__spec_light_mask(&m->lights[i]), tg3__msgs_light,
                         "/extensions/KHR_lights_punctual/lights", "lights", i);
    for (i = 0; i < m->animations_count; ++i)
        tg3__spec_report(&rep, tg3__spec_animation_mask(&m->animations[i]), tg3__msgs_anim, "/animations", "animations", i);
    return rep.violations;
}

/* Runs all post-parse checks. Returns TG3_OK or the code of the first failing
 * rule class. */
static tg3_error_code tg3__validate_model(tg3__parse_ctx *ctx, const tg3_model *m) {
    tg3_error_code ret = TG3_OK;
    if (ctx->opts.validate_indices && !tg3__validate_indices(ctx, m)) {
        ret = TG3_ERR_INVALID_INDEX;
    }
    if (ctx->opts.validate_ranges && !tg3__validate_resources(ctx, m)) {
        if (ret == TG3_OK) ret = TG3_ERR_INVALID_ACCESSOR;
    }
    if (tg3__validate_spec(ctx, m) > 0u && ctx->opts.strictness == TG3_STRICT) {
        if (ret == TG3_OK) ret = TG3_ERR_INVALID_VALUE;
    }
    return ret;
}

TINYGLTF3_API tg3_error_code tg3_validate(const tg3_model *model,
                                          tg3_strictness strictness,
                                          tg3_error_stack *errors) {
    tg3__parse_ctx ctx;
    if (!model) return TG3_ERR_INVALID_VALUE;
    TINYGLTF3_MEMSET(&ctx, 0, sizeof(ctx));
    ctx.arena = model->arena_;
    ctx.errors = errors;
    tg3_parse_options_init(&ctx.opts);
    ctx.opts.strictness = strictness;
    return tg3__validate_model(&ctx, model);
}

static tg3_error_code tg3__parse_from_json(tg3__parse_ctx *ctx, const tg3json_value *json_doc, tg3_model *model) {
    const tg3json_value *asset_it = tg3json_object_get(json_doc, "asset");
    const tg3json_value *ext_it;
    if (tg3__json_is_object(asset_it)) {
        tg3__parse_asset(ctx, asset_it, &model->asset);
    } else if (ctx->opts.required_sections & TG3_REQUIRE_VERSION) {
        tg3__error_push(ctx->errors, TG3_SEVERITY_ERROR, TG3_ERR_MISSING_REQUIRED,
                        "Missing required 'asset' property", "/", -1);
        return TG3_ERR_MISSING_REQUIRED;
    }
    if (ctx->opts.stream && ctx->opts.stream->on_asset) {
        tg3_stream_action sa = ctx->opts.stream->on_asset(&model->asset, ctx->opts.stream->user_data);
        if (sa == TG3_STREAM_ABORT) return TG3_ERR_STREAM_ABORTED;
    }
    tg3__parse_string_array(ctx, json_doc, "extensionsUsed", &model->extensions_used, &model->extensions_used_count, 0, "/");
    tg3__parse_string_array(ctx, json_doc, "extensionsRequired", &model->extensions_required, &model->extensions_required_count, 0, "/");
    tg3__parse_int_array(ctx, json_doc, "thumbnails", &model->thumbnails, &model->thumbnails_count, 0, "/");
    TG3__PARSE_ARRAY_SIMPLE(ctx, json_doc, "files", tg3_file, model->files, model->files_count, tg3__parse_file);
    model->default_scene = -1;
    tg3__parse_int(ctx, json_doc, "scene", &model->default_scene, 0, "/");

    TG3__PARSE_ARRAY_IDX(ctx, json_doc, "buffers", tg3_buffer, model->buffers, model->buffers_count, tg3__parse_buffer);
    TG3__STREAM_CB(on_buffer, model->buffers, model->buffers_count);
    TG3__PARSE_ARRAY_SIMPLE(ctx, json_doc, "bufferViews", tg3_buffer_view, model->buffer_views, model->buffer_views_count, tg3__parse_buffer_view);
    TG3__STREAM_CB(on_buffer_view, model->buffer_views, model->buffer_views_count);
    TG3__PARSE_ARRAY_SIMPLE(ctx, json_doc, "accessors", tg3_accessor, model->accessors, model->accessors_count, tg3__parse_accessor);
    TG3__STREAM_CB(on_accessor, model->accessors, model->accessors_count);
    TG3__PARSE_ARRAY_SIMPLE(ctx, json_doc, "meshes", tg3_mesh, model->meshes, model->meshes_count, tg3__parse_mesh);
    TG3__STREAM_CB(on_mesh, model->meshes, model->meshes_count);
    TG3__PARSE_ARRAY_SIMPLE(ctx, json_doc, "nodes", tg3_node, model->nodes, model->nodes_count, tg3__parse_node);
    TG3__STREAM_CB(on_node, model->nodes, model->nodes_count);
    TG3__PARSE_ARRAY_SIMPLE(ctx, json_doc, "materials", tg3_material, model->materials, model->materials_count, tg3__parse_material);
    TG3__STREAM_CB(on_material, model->materials, model->materials_count);
    TG3__PARSE_ARRAY_SIMPLE(ctx, json_doc, "textures", tg3_texture, model->textures, model->textures_count, tg3__parse_texture);
    TG3__STREAM_CB(on_texture, model->textures, model->textures_count);
    TG3__PARSE_ARRAY_SIMPLE(ctx, json_doc, "samplers", tg3_sampler, model->samplers, model->samplers_count, tg3__parse_sampler);
    TG3__STREAM_CB(on_sampler, model->samplers, model->samplers_count);
    TG3__PARSE_ARRAY_IDX(ctx, json_doc, "images", tg3_image, model->images, model->images_count, tg3__parse_image);
    TG3__STREAM_CB(on_image, model->images, model->images_count);
    TG3__PARSE_ARRAY_SIMPLE(ctx, json_doc, "skins", tg3_skin, model->skins, model->skins_count, tg3__parse_skin);
    TG3__STREAM_CB(on_skin, model->skins, model->skins_count);
    TG3__PARSE_ARRAY_SIMPLE(ctx, json_doc, "animations", tg3_animation, model->animations, model->animations_count, tg3__parse_animation);
    TG3__STREAM_CB(on_animation, model->animations, model->animations_count);
    TG3__PARSE_ARRAY_SIMPLE(ctx, json_doc, "cameras", tg3_camera, model->cameras, model->cameras_count, tg3__parse_camera);
    TG3__STREAM_CB(on_camera, model->cameras, model->cameras_count);
    TG3__PARSE_ARRAY_SIMPLE(ctx, json_doc, "scenes", tg3_scene, model->scenes, model->scenes_count, tg3__parse_scene);
    if (model->scenes_count > 1 && tg3_str_equals_cstr(model->asset.version, "2.1")) {
        tg3__error_push(ctx->errors, TG3_SEVERITY_WARNING, TG3_ERR_INVALID_VALUE,
                        "Multiple scenes are deprecated in glTF 2.1 (spec-unstable)", "/", -1);
    }
    TG3__STREAM_CB(on_scene, model->scenes, model->scenes_count);

    ext_it = tg3json_object_get(json_doc, "extensions");
    if (tg3__json_is_object(ext_it)) {
        const tg3json_value *lights_ext = tg3json_object_get(ext_it, "KHR_lights_punctual");
        const tg3json_value *audio_ext = tg3json_object_get(ext_it, "KHR_audio");
        if (tg3__json_is_object(lights_ext)) {
            TG3__PARSE_ARRAY_SIMPLE(ctx, lights_ext, "lights", tg3_light, model->lights, model->lights_count, tg3__parse_light);
            TG3__STREAM_CB(on_light, model->lights, model->lights_count);
        }
        if (tg3__json_is_object(audio_ext)) {
            TG3__PARSE_ARRAY_SIMPLE(ctx, audio_ext, "sources", tg3_audio_source, model->audio_sources, model->audio_sources_count, tg3__parse_audio_source);
            TG3__PARSE_ARRAY_SIMPLE(ctx, audio_ext, "emitters", tg3_audio_emitter, model->audio_emitters, model->audio_emitters_count, tg3__parse_audio_emitter);
        }
    }
    tg3__parse_extras_and_extensions(ctx, json_doc, &model->ext);
    {
        tg3_error_code verr = tg3__validate_model(ctx, model);
        if (verr != TG3_OK) return verr;
    }
    return (ctx->errors && ctx->errors->has_error) ? TG3_ERR_JSON_PARSE : TG3_OK;
}

static void tg3__json_parse_options_from_tg3(const tg3_parse_options *options,
                                             tg3json_parse_options *json_options) {
    TINYGLTF3_MEMSET(json_options, 0, sizeof(*json_options));
    json_options->depth_limit = TINYGLTF3_MAX_NESTING_DEPTH;
    json_options->memory_budget = options ? (size_t)options->memory.memory_budget : 0;
    json_options->max_single_alloc = options ? (size_t)options->memory.max_single_alloc : 0;
    json_options->max_string_length = TINYGLTF3_MAX_STRING_LENGTH;
    json_options->parse_float32 = options ? options->parse_float32 : 0;
}

/* ---- Verified core: GLB framing -------------------------------------------
 * tg3__glb_frame_parse is pure (no allocation, no globals, no libc calls) and
 * is kept inside the C subset modelled by formal/GlTF/C (see formal/README.md).
 * Its Lean counterpart is GlTF.Glb.parseFrame; keep the two in sync. */
typedef struct tg3__glb_frame {
    uint64_t json_off;
    uint64_t json_len;
    uint64_t bin_off;
    uint64_t bin_len;
    int32_t  has_json;
    int32_t  has_bin;
    int32_t  is64;
} tg3__glb_frame;

static uint32_t tg3__rd_u32le(const uint8_t *p, uint64_t off) {
    return (uint32_t)p[off] | ((uint32_t)p[off + 1u] << 8) |
           ((uint32_t)p[off + 2u] << 16) | ((uint32_t)p[off + 3u] << 24);
}

static uint64_t tg3__rd_u64le(const uint8_t *p, uint64_t off) {
    return (uint64_t)tg3__rd_u32le(p, off) | ((uint64_t)tg3__rd_u32le(p, off + 4u) << 32);
}

/* Precondition: data points to at least `size` readable bytes. */
static tg3_error_code tg3__glb_frame_parse(const uint8_t *data, uint64_t size,
                                           tg3__glb_frame *f) {
    uint32_t version;
    uint32_t chunk_type;
    uint64_t total;
    uint64_t off;
    uint64_t hdr;
    uint64_t clen;
    uint64_t pad;
    f->json_off = 0; f->json_len = 0; f->bin_off = 0; f->bin_len = 0;
    f->has_json = 0; f->has_bin = 0; f->is64 = 0;
    if (size < 12u) return TG3_ERR_GLB_INVALID_HEADER;
    if (data[0] != 0x67u || data[1] != 0x6Cu || data[2] != 0x54u || data[3] != 0x46u) {
        return TG3_ERR_GLB_INVALID_MAGIC;
    }
    version = tg3__rd_u32le(data, 4u);
    if (version == 2u) {
        total = (uint64_t)tg3__rd_u32le(data, 8u);
        off = 12u;
        hdr = 8u;
    } else if (version == 3u) {
        /* glTF 2.1 (spec-unstable): 64-bit total length and chunk lengths. */
        if (size < 16u) return TG3_ERR_GLB_INVALID_HEADER;
        total = tg3__rd_u64le(data, 8u);
        off = 16u;
        hdr = 12u;
        f->is64 = 1;
    } else {
        return TG3_ERR_GLB_INVALID_VERSION;
    }
    if (total != size) return TG3_ERR_GLB_SIZE_MISMATCH;
    /* Invariant: off <= size. All arithmetic below is overflow-free. */
    while (size - off >= hdr) {
        if (hdr == 12u) {
            clen = tg3__rd_u64le(data, off);
            chunk_type = tg3__rd_u32le(data, off + 8u);
        } else {
            clen = (uint64_t)tg3__rd_u32le(data, off);
            chunk_type = tg3__rd_u32le(data, off + 4u);
        }
        off = off + hdr;
        if (clen > size - off) return TG3_ERR_GLB_CHUNK_ERROR;
        if (chunk_type == 0x4E4F534Au) {
            f->json_off = off; f->json_len = clen; f->has_json = 1;
        } else if (chunk_type == 0x004E4942u) {
            f->bin_off = off; f->bin_len = clen; f->has_bin = 1;
        }
        off = off + clen;
        pad = (4u - (off & 3u)) & 3u;
        if (pad > size - off) pad = size - off;
        off = off + pad;
    }
    if (!f->has_json) return TG3_ERR_GLB_CHUNK_ERROR;
    return TG3_OK;
}

/* Verified core: GLB layout for the writer. Computes chunk offsets/lengths
 * (lengths padded to 4 bytes) and the total size. Returns 0 if the container
 * cannot represent the payload (GLB v2 is limited to 2^32-1 bytes). */
/* Verified core: the 4-byte-aligned size of `n` bytes. Written as
 * `(n + 3) / 4 * 4` so it matches `Glb.align4` definitionally (identical to
 * `(n + 3) & ~3` for `n + 3 < 2^64`). */
static uint64_t tg3__glb_align4(uint64_t n) {
    return ((n + 3u) / 4u) * 4u;
}

static int tg3__glb_layout(uint64_t json_len, uint64_t bin_len, int32_t is64,
                           tg3__glb_frame *f, uint64_t *total_out) {
    uint64_t limit;
    uint64_t start;
    uint64_t hdr;
    uint64_t jp;
    uint64_t bp;
    uint64_t total;
    f->json_off = 0; f->json_len = 0; f->bin_off = 0; f->bin_len = 0;
    f->has_json = 0; f->has_bin = 0; f->is64 = is64 ? 1 : 0;
    *total_out = 0;
    if (is64) { limit = 0xFFFFFFFFFFFFFFFFull; start = 16u; hdr = 12u; }
    else      { limit = 0xFFFFFFFFull;         start = 12u; hdr = 8u; }
    if (json_len > limit - 3u) return 0;
    jp = tg3__glb_align4(json_len);
    if (jp > limit - start - hdr) return 0;
    total = start + hdr + jp;
    f->json_off = start + hdr;
    f->json_len = jp;
    f->has_json = 1;
    if (bin_len > 0u) {
        if (bin_len > limit - 3u) return 0;
        bp = tg3__glb_align4(bin_len);
        if (hdr > limit - total || bp > limit - total - hdr) return 0;
        f->bin_off = total + hdr;
        f->bin_len = bp;
        f->has_bin = 1;
        total = total + hdr + bp;
    }
    *total_out = total;
    return 1;
}

static void tg3__wr_u32le(uint8_t *p, uint64_t off, uint32_t v) {
    p[off] = (uint8_t)(v & 0xFFu);
    p[off + 1u] = (uint8_t)((v >> 8) & 0xFFu);
    p[off + 2u] = (uint8_t)((v >> 16) & 0xFFu);
    p[off + 3u] = (uint8_t)((v >> 24) & 0xFFu);
}

static void tg3__wr_u64le(uint8_t *p, uint64_t off, uint64_t v) {
    tg3__wr_u32le(p, off, (uint32_t)(v & 0xFFFFFFFFu));
    tg3__wr_u32le(p, off + 4u, (uint32_t)(v >> 32));
}

/* Verified core: writes the GLB header and chunk headers described by a
 * frame produced by tg3__glb_layout. Precondition: out has `total` bytes. */
/* Verified core: GLB magic ("glTF"). */
static void tg3__glb_write_magic(uint8_t *out) {
    out[0] = 0x67u;
    out[1] = 0x6Cu;
    out[2] = 0x54u;
    out[3] = 0x46u;
}

/* Verified core: GLB v2 (32-bit) container and chunk headers. */
static void tg3__glb_write_header32(uint8_t *out, const tg3__glb_frame *f, uint32_t total) {
    tg3__wr_u32le(out, 4u, 2u);
    tg3__wr_u32le(out, 8u, total);
    tg3__wr_u32le(out, f->json_off - 8u, (uint32_t)f->json_len);
    tg3__wr_u32le(out, f->json_off - 4u, 0x4E4F534Au);
    if (f->has_bin) {
        tg3__wr_u32le(out, f->bin_off - 8u, (uint32_t)f->bin_len);
        tg3__wr_u32le(out, f->bin_off - 4u, 0x004E4942u);
    }
}

/* Verified core: GLB v3 (64-bit, glTF 2.1, spec-unstable) container and chunk
 * headers. */
static void tg3__glb_write_header64(uint8_t *out, const tg3__glb_frame *f, uint64_t total) {
    tg3__wr_u32le(out, 4u, 3u);
    tg3__wr_u64le(out, 8u, total);
    tg3__wr_u64le(out, f->json_off - 12u, f->json_len);
    tg3__wr_u32le(out, f->json_off - 4u, 0x4E4F534Au);
    if (f->has_bin) {
        tg3__wr_u64le(out, f->bin_off - 12u, f->bin_len);
        tg3__wr_u32le(out, f->bin_off - 4u, 0x004E4942u);
    }
}

/* Verified core: writes the GLB header and chunk headers described by `f`. */
static void tg3__glb_write_headers(uint8_t *out, const tg3__glb_frame *f, uint64_t total) {
    tg3__glb_write_magic(out);
    if (f->is64) {
        tg3__glb_write_header64(out, f, total);
    } else {
        tg3__glb_write_header32(out, f, (uint32_t)total);
    }
}



static tg3_error_code tg3__parse_glb_header(const uint8_t *data, uint64_t size,
                                            const uint8_t **json_out, uint64_t *json_size_out,
                                            const uint8_t **bin_out, uint64_t *bin_size_out,
                                            int32_t *is64_out,
                                            tg3_error_stack *errors) {
    tg3__glb_frame f;
    tg3_error_code err = tg3__glb_frame_parse(data, size, &f);
    *json_out = NULL; *json_size_out = 0; *bin_out = NULL; *bin_size_out = 0;
    *is64_out = f.is64;
    switch (err) {
        case TG3_OK:
            break;
        case TG3_ERR_GLB_INVALID_HEADER:
            tg3__error_push(errors, TG3_SEVERITY_ERROR, err, "GLB data too small for header", NULL, -1);
            return err;
        case TG3_ERR_GLB_INVALID_MAGIC:
            tg3__error_push(errors, TG3_SEVERITY_ERROR, err, "Invalid GLB magic bytes", NULL, -1);
            return err;
        case TG3_ERR_GLB_INVALID_VERSION:
            tg3__error_push(errors, TG3_SEVERITY_ERROR, err,
                            "Unsupported GLB version (expected 2, or 3 for glTF 2.1)", NULL, -1);
            return err;
        case TG3_ERR_GLB_SIZE_MISMATCH:
            tg3__error_push(errors, TG3_SEVERITY_ERROR, err,
                            "GLB total length does not match data size", NULL, -1);
            return err;
        default:
            tg3__error_push(errors, TG3_SEVERITY_ERROR, TG3_ERR_GLB_CHUNK_ERROR,
                            "GLB chunk exceeds data size or JSON chunk is missing", NULL, -1);
            return TG3_ERR_GLB_CHUNK_ERROR;
    }
    *json_out = data + f.json_off;
    *json_size_out = f.json_len;
    if (f.has_bin) {
        *bin_out = data + f.bin_off;
        *bin_size_out = f.bin_len;
    }
    return TG3_OK;
}

TINYGLTF3_API tg3_error_code tg3_parse(tg3_model *model, tg3_error_stack *errors,
                                       const uint8_t *json_data, uint64_t json_size,
                                       const char *base_dir, uint32_t base_dir_len,
                                       const tg3_parse_options *options) {
    tg3_parse_options default_opts;
    tg3_arena *arena;
    tg3__parse_ctx ctx;
    tg3json_value json_doc;
    tg3json_parse_options json_options;
    const char *error_pos = NULL;
    tg3_error_code ret;
    int parsed_ok;
    if (!model) return TG3_ERR_JSON_PARSE;
    tg3__model_init(model);
    if (!json_data) return TG3_ERR_JSON_PARSE;
    if (!options) { tg3_parse_options_init(&default_opts); options = &default_opts; }
    arena = tg3__arena_create(&options->memory);
    if (!arena) {
        tg3__error_push(errors, TG3_SEVERITY_ERROR, TG3_ERR_OUT_OF_MEMORY, "Failed to create arena", NULL, -1);
        return TG3_ERR_OUT_OF_MEMORY;
    }
    model->arena_ = arena;
    tg3__json_parse_options_from_tg3(options, &json_options);
    parsed_ok = tg3json_parse_n_opts((const char *)json_data, (size_t)json_size,
                                     &json_options, &json_doc, &error_pos);
    if (!parsed_ok || json_doc.type != TG3JSON_OBJECT) {
        tg3__error_push(errors, TG3_SEVERITY_ERROR, TG3_ERR_JSON_PARSE, "Failed to parse JSON", NULL,
                        error_pos ? (int64_t)(error_pos - (const char *)json_data) : -1);
        if (parsed_ok) tg3json_value_free(&json_doc);
        /* Keep arena alive so error messages (arena-allocated) stay valid for
         * the caller; tg3_model_free is the sole arena owner on the error path. */
        return TG3_ERR_JSON_PARSE;
    }
    TINYGLTF3_MEMSET(&ctx, 0, sizeof(ctx));
    ctx.arena = arena;
    ctx.errors = errors;
    ctx.opts = *options;
    ctx.base_dir = base_dir;
    ctx.base_dir_len = base_dir_len;
#if defined(TINYGLTF3_ENABLE_FS) && !defined(TINYGLTF3_NO_STDLIB)
    tg3__set_default_fs(&ctx.opts.fs);
#endif
    ret = tg3__parse_from_json(&ctx, &json_doc, model);
    tg3json_value_free(&json_doc);
    /* Arena stays attached to model->arena_ on both success and failure;
     * tg3_model_free reclaims it. Destroying here would dangle arena-allocated
     * error messages on the user-facing tg3_error_stack. */
    return ret;
}

TINYGLTF3_API tg3_error_code tg3_parse_glb(tg3_model *model, tg3_error_stack *errors,
                                           const uint8_t *glb_data, uint64_t glb_size,
                                           const char *base_dir, uint32_t base_dir_len,
                                           const tg3_parse_options *options) {
    const uint8_t *json_chunk = NULL;
    uint64_t json_chunk_size = 0;
    const uint8_t *bin_chunk = NULL;
    uint64_t bin_chunk_size = 0;
    int32_t glb_is64 = 0;
    tg3_parse_options default_opts;
    tg3_arena *arena;
    tg3__parse_ctx ctx;
    tg3json_value json_doc;
    tg3json_parse_options json_options;
    const char *error_pos = NULL;
    tg3_error_code err;
    int parsed_ok;
    /* Initialize model before any failure-return so callers can safely call
     * tg3_model_free() on the error path; the GLB header parse must not run
     * against a model whose arena_ field is uninitialized garbage. */
    if (!model) return TG3_ERR_GLB_INVALID_HEADER;
    tg3__model_init(model);
    if (!glb_data) return TG3_ERR_GLB_INVALID_HEADER;
    err = tg3__parse_glb_header(glb_data, glb_size, &json_chunk, &json_chunk_size, &bin_chunk, &bin_chunk_size, &glb_is64, errors);
    if (err != TG3_OK) return err;
    if (glb_is64) {
        tg3__error_push(errors, TG3_SEVERITY_WARNING, TG3_ERR_GLB_INVALID_VERSION,
                        "GLB version 3 (glTF 2.1 64-bit container) is spec-unstable", NULL, -1);
    }
    if (!options) { tg3_parse_options_init(&default_opts); options = &default_opts; }
    arena = tg3__arena_create(&options->memory);
    if (!arena) {
        tg3__error_push(errors, TG3_SEVERITY_ERROR, TG3_ERR_OUT_OF_MEMORY, "Failed to create arena", NULL, -1);
        return TG3_ERR_OUT_OF_MEMORY;
    }
    model->arena_ = arena;
    tg3__json_parse_options_from_tg3(options, &json_options);
    parsed_ok = tg3json_parse_n_opts((const char *)json_chunk, (size_t)json_chunk_size,
                                     &json_options, &json_doc, &error_pos);
    if (!parsed_ok || json_doc.type != TG3JSON_OBJECT) {
        tg3__error_push(errors, TG3_SEVERITY_ERROR, TG3_ERR_JSON_PARSE, "Failed to parse GLB JSON chunk", NULL,
                        error_pos ? (int64_t)(error_pos - (const char *)json_chunk) : -1);
        if (parsed_ok) tg3json_value_free(&json_doc);
        /* Keep arena alive so error messages stay valid; model_free owns it. */
        return TG3_ERR_JSON_PARSE;
    }
    TINYGLTF3_MEMSET(&ctx, 0, sizeof(ctx));
    ctx.arena = arena;
    ctx.errors = errors;
    ctx.opts = *options;
    ctx.base_dir = base_dir;
    ctx.base_dir_len = base_dir_len;
    ctx.is_binary = 1;
    ctx.bin_data = bin_chunk;
    ctx.bin_size = bin_chunk_size;
#if defined(TINYGLTF3_ENABLE_FS) && !defined(TINYGLTF3_NO_STDLIB)
    tg3__set_default_fs(&ctx.opts.fs);
#endif
    err = tg3__parse_from_json(&ctx, &json_doc, model);
    tg3json_value_free(&json_doc);
    /* Arena stays attached to model->arena_ on both paths; model_free owns it. */
    return err;
}

TINYGLTF3_API tg3_error_code tg3_parse_auto(tg3_model *model, tg3_error_stack *errors,
                                            const uint8_t *data, uint64_t size,
                                            const char *base_dir, uint32_t base_dir_len,
                                            const tg3_parse_options *options) {
    if (!model) return TG3_ERR_JSON_PARSE;
    if (!data && size > 0) {
        tg3__model_init(model);
        return TG3_ERR_JSON_PARSE;
    }
    if (size >= 4 && data[0] == 'g' && data[1] == 'l' && data[2] == 'T' && data[3] == 'F') {
        return tg3_parse_glb(model, errors, data, size, base_dir, base_dir_len, options);
    }
    return tg3_parse(model, errors, data, size, base_dir, base_dir_len, options);
}

TINYGLTF3_API tg3_error_code tg3_parse_file(tg3_model *model, tg3_error_stack *errors,
                                            const char *filename, uint32_t filename_len,
                                            const tg3_parse_options *options) {
    tg3_parse_options opts;
    uint8_t *file_data = NULL;
    uint64_t file_size = 0;
    char base_dir_buf[4096];
    uint32_t base_dir_len = 0;
    tg3_error_code result;
    uint32_t i;
    if (!model) return TG3_ERR_FILE_NOT_FOUND;
    tg3__model_init(model);
    if (!filename) return TG3_ERR_FILE_NOT_FOUND;
    if (options) opts = *options;
    else tg3_parse_options_init(&opts);
#if defined(TINYGLTF3_ENABLE_FS) && !defined(TINYGLTF3_NO_STDLIB)
    tg3__set_default_fs(&opts.fs);
#endif
    if (!opts.fs.read_file) {
        tg3__error_push(errors, TG3_SEVERITY_ERROR, TG3_ERR_FS_NOT_AVAILABLE,
                        "No filesystem callbacks. Define TINYGLTF3_ENABLE_FS or provide fs callbacks.", NULL, -1);
        return TG3_ERR_FS_NOT_AVAILABLE;
    }
    if (!opts.fs.read_file(&file_data, &file_size, filename, filename_len, opts.fs.user_data) || !file_data) {
        tg3__error_push(errors, TG3_SEVERITY_ERROR, TG3_ERR_FILE_NOT_FOUND,
                        "Failed to read file", NULL, -1);
        return TG3_ERR_FILE_NOT_FOUND;
    }
    TINYGLTF3_MEMSET(base_dir_buf, 0, sizeof(base_dir_buf));
    for (i = 0; i < filename_len; ++i) {
        if (filename[i] == '/' || filename[i] == '\\') base_dir_len = i;
    }
    if (base_dir_len > 0) {
        TINYGLTF3_MEMCPY(base_dir_buf, filename, base_dir_len);
        base_dir_buf[base_dir_len] = '\0';
    }
    result = tg3_parse_auto(model, errors, file_data, file_size, base_dir_buf, base_dir_len, &opts);
    if (opts.fs.free_file) opts.fs.free_file(file_data, file_size, opts.fs.user_data);
    return result;
}

TINYGLTF3_API void tg3_model_free(tg3_model *model) {
    if (!model) return;
    if (model->arena_) tg3__arena_destroy(model->arena_);
    TINYGLTF3_MEMSET(model, 0, sizeof(*model));
    model->default_scene = -1;
}

static char *tg3__b64_encode(const uint8_t *input, size_t input_len, size_t *out_len) {
    static const char chars[] =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    size_t enc_len = ((input_len + 2u) / 3u) * 4u;
    char *out = (char *)TINYGLTF3_MALLOC(enc_len + 1u);
    size_t i;
    size_t j = 0;
    if (!out) return NULL;
    for (i = 0; i < input_len; i += 3u) {
        uint32_t a = input[i];
        uint32_t b = (i + 1u < input_len) ? input[i + 1u] : 0u;
        uint32_t c = (i + 2u < input_len) ? input[i + 2u] : 0u;
        uint32_t triple = (a << 16u) | (b << 8u) | c;
        out[j++] = chars[(triple >> 18u) & 0x3Fu];
        out[j++] = chars[(triple >> 12u) & 0x3Fu];
        out[j++] = (i + 1u < input_len) ? chars[(triple >> 6u) & 0x3Fu] : '=';
        out[j++] = (i + 2u < input_len) ? chars[triple & 0x3Fu] : '=';
    }
    out[j] = '\0';
    if (out_len) *out_len = enc_len;
    return out;
}

static const char *tg3__accessor_type_to_string(int type) {
    switch (type) {
        case TG3_TYPE_SCALAR: return "SCALAR";
        case TG3_TYPE_VEC2: return "VEC2";
        case TG3_TYPE_VEC3: return "VEC3";
        case TG3_TYPE_VEC4: return "VEC4";
        case TG3_TYPE_MAT2: return "MAT2";
        case TG3_TYPE_MAT3: return "MAT3";
        case TG3_TYPE_MAT4: return "MAT4";
        default: return "";
    }
}

static int tg3__json_set_take(tg3json_value *obj, const char *key, tg3json_value *value) {
    if (!tg3json_object_set_take(obj, key, value)) {
        tg3json_value_free(value);
        return 0;
    }
    return 1;
}

static int tg3__json_push_take(tg3json_value *arr, tg3json_value *value) {
    if (!tg3json_array_append_take(arr, value)) {
        tg3json_value_free(value);
        return 0;
    }
    return 1;
}

static int tg3__json_set_int(tg3json_value *obj, const char *key, int64_t value) {
    tg3json_value tmp;
    tg3json_value_init_int(&tmp, value);
    return tg3__json_set_take(obj, key, &tmp);
}

static int tg3__json_set_real(tg3json_value *obj, const char *key, double value) {
    tg3json_value tmp;
    tg3json_value_init_real(&tmp, value);
    return tg3__json_set_take(obj, key, &tmp);
}

static int tg3__json_set_bool(tg3json_value *obj, const char *key, int value) {
    tg3json_value tmp;
    tg3json_value_init_bool(&tmp, value);
    return tg3__json_set_take(obj, key, &tmp);
}

static int tg3__json_set_string_n(tg3json_value *obj, const char *key, const char *str, size_t len) {
    tg3json_value tmp;
    if (!tg3json_value_init_string_n(&tmp, str, len)) return 0;
    return tg3__json_set_take(obj, key, &tmp);
}

static int tg3__json_set_string(tg3json_value *obj, const char *key, const char *str) {
    return tg3__json_set_string_n(obj, key, str, str ? TINYGLTF3_STRLEN(str) : 0);
}

static int tg3__json_array_append_int(tg3json_value *arr, int64_t value) {
    tg3json_value tmp;
    tg3json_value_init_int(&tmp, value);
    return tg3__json_push_take(arr, &tmp);
}

static int tg3__json_array_append_real(tg3json_value *arr, double value) {
    tg3json_value tmp;
    tg3json_value_init_real(&tmp, value);
    return tg3__json_push_take(arr, &tmp);
}

static int tg3__json_ensure_object(tg3json_value *obj, const char *key, tg3json_value **out_child) {
    tg3json_value *existing = tg3json_object_get_mut(obj, key);
    if (existing) {
        if (existing->type != TG3JSON_OBJECT) return 0;
        *out_child = existing;
        return 1;
    }
    {
        tg3json_value tmp;
        tg3json_value_init_object(&tmp);
        if (!tg3__json_set_take(obj, key, &tmp)) return 0;
    }
    existing = tg3json_object_get_mut(obj, key);
    if (!existing || existing->type != TG3JSON_OBJECT) return 0;
    *out_child = existing;
    return 1;
}

static int tg3__json_ensure_array(tg3json_value *obj, const char *key, tg3json_value **out_child) {
    tg3json_value *existing = tg3json_object_get_mut(obj, key);
    if (existing) {
        if (existing->type != TG3JSON_ARRAY) return 0;
        *out_child = existing;
        return 1;
    }
    {
        tg3json_value tmp;
        tg3json_value_init_array(&tmp);
        if (!tg3__json_set_take(obj, key, &tmp)) return 0;
    }
    existing = tg3json_object_get_mut(obj, key);
    if (!existing || existing->type != TG3JSON_ARRAY) return 0;
    *out_child = existing;
    return 1;
}

static int tg3__serialize_str(tg3json_value *o, const char *key, tg3_str val) {
    if (!val.data || val.len == 0) return 1;
    return tg3__json_set_string_n(o, key, val.data, val.len);
}

static int tg3__serialize_int(tg3json_value *o, const char *key, int32_t val,
                              int32_t default_val, int write_defaults) {
    if (val == default_val && !write_defaults) return 1;
    return tg3__json_set_int(o, key, val);
}

static int tg3__serialize_uint64(tg3json_value *o, const char *key, uint64_t val,
                                 uint64_t default_val, int write_defaults) {
    if (val == default_val && !write_defaults) return 1;
    return tg3__json_set_int(o, key, (int64_t)val);
}

static int tg3__serialize_double(tg3json_value *o, const char *key, double val,
                                 double default_val, int write_defaults) {
    if (tg3__fabs(val - default_val) <= 1e-12 && !write_defaults) return 1;
    return tg3__json_set_real(o, key, val);
}

static int tg3__serialize_bool(tg3json_value *o, const char *key, int32_t val,
                               int32_t default_val, int write_defaults) {
    if (val == default_val && !write_defaults) return 1;
    return tg3__json_set_bool(o, key, val != 0);
}

static int tg3__json_from_double_array(const double *arr, uint32_t count, tg3json_value *out) {
    uint32_t i;
    tg3json_value_init_array(out);
    for (i = 0; i < count; ++i) {
        if (!tg3__json_array_append_real(out, arr[i])) {
            tg3json_value_free(out);
            return 0;
        }
    }
    return 1;
}

static int tg3__json_from_int_array(const int32_t *arr, uint32_t count, tg3json_value *out) {
    uint32_t i;
    tg3json_value_init_array(out);
    for (i = 0; i < count; ++i) {
        if (!tg3__json_array_append_int(out, arr[i])) {
            tg3json_value_free(out);
            return 0;
        }
    }
    return 1;
}

static int tg3__json_from_string_array(const tg3_str *arr, uint32_t count, tg3json_value *out) {
    uint32_t i;
    tg3json_value_init_array(out);
    for (i = 0; i < count; ++i) {
        tg3json_value tmp;
        if (!arr[i].data) continue;
        if (!tg3json_value_init_string_n(&tmp, arr[i].data, arr[i].len)) {
            tg3json_value_free(out);
            return 0;
        }
        if (!tg3__json_push_take(out, &tmp)) {
            tg3json_value_free(out);
            return 0;
        }
    }
    return 1;
}

static int tg3__serialize_double_array(tg3json_value *o, const char *key,
                                       const double *arr, uint32_t count) {
    tg3json_value tmp;
    if (!arr || count == 0) return 1;
    if (!tg3__json_from_double_array(arr, count, &tmp)) return 0;
    return tg3__json_set_take(o, key, &tmp);
}

static int tg3__serialize_int_array(tg3json_value *o, const char *key,
                                    const int32_t *arr, uint32_t count) {
    tg3json_value tmp;
    if (!arr || count == 0) return 1;
    if (!tg3__json_from_int_array(arr, count, &tmp)) return 0;
    return tg3__json_set_take(o, key, &tmp);
}

static int tg3__serialize_string_array(tg3json_value *o, const char *key,
                                       const tg3_str *arr, uint32_t count) {
    tg3json_value tmp;
    if (!arr || count == 0) return 1;
    if (!tg3__json_from_string_array(arr, count, &tmp)) return 0;
    return tg3__json_set_take(o, key, &tmp);
}

static int tg3__value_to_json(const tg3_value *v, tg3json_value *out) {
    uint32_t i;
    tg3json_value_init_null(out);
    if (!v) return 1;
    switch (v->type) {
        case TG3_VALUE_NULL:
            return 1;
        case TG3_VALUE_BOOL:
            tg3json_value_init_bool(out, v->bool_val != 0);
            return 1;
        case TG3_VALUE_INT:
            tg3json_value_init_int(out, v->int_val);
            return 1;
        case TG3_VALUE_REAL:
            tg3json_value_init_real(out, v->real_val);
            return 1;
        case TG3_VALUE_STRING:
            return tg3json_value_init_string_n(out,
                v->string_val.data ? v->string_val.data : "",
                v->string_val.data ? v->string_val.len : 0);
        case TG3_VALUE_ARRAY:
            tg3json_value_init_array(out);
            for (i = 0; i < v->array_count; ++i) {
                tg3json_value item;
                if (!tg3__value_to_json(&v->array_data[i], &item)) {
                    tg3json_value_free(out);
                    return 0;
                }
                if (!tg3__json_push_take(out, &item)) {
                    tg3json_value_free(out);
                    return 0;
                }
            }
            return 1;
        case TG3_VALUE_OBJECT:
            tg3json_value_init_object(out);
            for (i = 0; i < v->object_count; ++i) {
                tg3json_value item;
                if (!tg3__value_to_json(&v->object_data[i].value, &item)) {
                    tg3json_value_free(out);
                    return 0;
                }
                if (!tg3json_object_set_take_n(out,
                                               v->object_data[i].key.data ? v->object_data[i].key.data : "",
                                               v->object_data[i].key.data ? v->object_data[i].key.len : 0,
                                               &item)) {
                    tg3json_value_free(&item);
                    tg3json_value_free(out);
                    return 0;
                }
            }
            return 1;
        case TG3_VALUE_BINARY:
            /* Binary blobs cannot be represented as JSON; emit null. */
            return 1;
    }
    return 0; /* unreachable: all enum cases handled above. */
}

static int tg3__serialize_extras_ext(tg3json_value *o, const tg3_extras_ext *ee) {
    uint32_t i;
    if (!ee) return 1;
    if (ee->extras) {
        tg3json_value extras;
        if (!tg3__value_to_json(ee->extras, &extras)) return 0;
        if (!tg3__json_set_take(o, "extras", &extras)) return 0;
    }
    if (ee->extensions && ee->extensions_count > 0) {
        tg3json_value *exts = NULL;
        if (!tg3__json_ensure_object(o, "extensions", &exts)) return 0;
        for (i = 0; i < ee->extensions_count; ++i) {
            tg3json_value item;
            if (!tg3__value_to_json(&ee->extensions[i].value, &item)) return 0;
            if (!tg3json_object_set_take_n(exts,
                                           ee->extensions[i].name.data ? ee->extensions[i].name.data : "",
                                           ee->extensions[i].name.data ? ee->extensions[i].name.len : 0,
                                           &item)) {
                tg3json_value_free(&item);
                return 0;
            }
        }
    }
    if (ee->id.data && ee->id.len > 0) {
        if (!tg3__json_set_string_n(o, "id", ee->id.data, ee->id.len)) return 0;
    }
    return 1;
}

static int tg3__serialize_texture_info(tg3json_value *parent, const char *key,
                                       const tg3_texture_info *ti, int wd) {
    tg3json_value o;
    if (ti->index < 0) return 1;
    tg3json_value_init_object(&o);
    if (!tg3__json_set_int(&o, "index", ti->index) ||
        !tg3__serialize_int(&o, "texCoord", ti->tex_coord, 0, wd) ||
        !tg3__serialize_extras_ext(&o, &ti->ext) ||
        !tg3__json_set_take(parent, key, &o)) {
        tg3json_value_free(&o);
        return 0;
    }
    return 1;
}

static int tg3__serialize_normal_texture_info(tg3json_value *parent, const char *key,
                                              const tg3_normal_texture_info *ti, int wd) {
    tg3json_value o;
    if (ti->index < 0) return 1;
    tg3json_value_init_object(&o);
    if (!tg3__json_set_int(&o, "index", ti->index) ||
        !tg3__serialize_int(&o, "texCoord", ti->tex_coord, 0, wd) ||
        !tg3__serialize_double(&o, "scale", ti->scale, 1.0, wd) ||
        !tg3__serialize_extras_ext(&o, &ti->ext) ||
        !tg3__json_set_take(parent, key, &o)) {
        tg3json_value_free(&o);
        return 0;
    }
    return 1;
}

static int tg3__serialize_occlusion_texture_info(tg3json_value *parent, const char *key,
                                                 const tg3_occlusion_texture_info *ti, int wd) {
    tg3json_value o;
    if (ti->index < 0) return 1;
    tg3json_value_init_object(&o);
    if (!tg3__json_set_int(&o, "index", ti->index) ||
        !tg3__serialize_int(&o, "texCoord", ti->tex_coord, 0, wd) ||
        !tg3__serialize_double(&o, "strength", ti->strength, 1.0, wd) ||
        !tg3__serialize_extras_ext(&o, &ti->ext) ||
        !tg3__json_set_take(parent, key, &o)) {
        tg3json_value_free(&o);
        return 0;
    }
    return 1;
}

static int tg3__serialize_asset(const tg3_asset *a, int wd, tg3json_value *out) {
    (void)wd;
    tg3json_value_init_object(out);
    if (!tg3__serialize_str(out, "version", a->version) ||
        !tg3__serialize_str(out, "generator", a->generator) ||
        !tg3__serialize_str(out, "minVersion", a->min_version) ||
        !tg3__serialize_str(out, "copyright", a->copyright) ||
        !tg3__serialize_extras_ext(out, &a->ext)) {
        tg3json_value_free(out);
        return 0;
    }
    return 1;
}

static int tg3__serialize_buffer(const tg3_buffer *b, int wd, int embed, tg3json_value *out) {
    (void)wd;
    tg3json_value_init_object(out);
    if (!tg3__serialize_str(out, "name", b->name) ||
        !tg3__json_set_int(out, "byteLength",
                           (int64_t)(b->byte_length ? b->byte_length : b->data.count))) {
        tg3json_value_free(out);
        return 0;
    }
    if (b->uri.data && b->uri.len > 0) {
        if (!tg3__serialize_str(out, "uri", b->uri)) {
            tg3json_value_free(out);
            return 0;
        }
    } else if (embed && b->data.data && b->data.count > 0) {
        size_t enc_len = 0;
        char *encoded = tg3__b64_encode(b->data.data, (size_t)b->data.count, &enc_len);
        const char prefix[] = "data:application/octet-stream;base64,";
        size_t prefix_len = sizeof(prefix) - 1u;
        char *uri;
        if (!encoded) {
            tg3json_value_free(out);
            return 0;
        }
        uri = (char *)TINYGLTF3_MALLOC(prefix_len + enc_len + 1u);
        if (!uri) {
            TINYGLTF3_FREE(encoded);
            tg3json_value_free(out);
            return 0;
        }
        TINYGLTF3_MEMCPY(uri, prefix, prefix_len);
        TINYGLTF3_MEMCPY(uri + prefix_len, encoded, enc_len);
        uri[prefix_len + enc_len] = '\0';
        TINYGLTF3_FREE(encoded);
        if (!tg3__json_set_string_n(out, "uri", uri, prefix_len + enc_len)) {
            TINYGLTF3_FREE(uri);
            tg3json_value_free(out);
            return 0;
        }
        TINYGLTF3_FREE(uri);
    }
    if (!tg3__serialize_extras_ext(out, &b->ext)) {
        tg3json_value_free(out);
        return 0;
    }
    return 1;
}

static int tg3__serialize_buffer_view(const tg3_buffer_view *bv, int wd, tg3json_value *out) {
    tg3json_value_init_object(out);
    if (!tg3__serialize_str(out, "name", bv->name) ||
        !tg3__json_set_int(out, "buffer", bv->buffer) ||
        !tg3__json_set_int(out, "byteLength", (int64_t)bv->byte_length) ||
        !tg3__serialize_uint64(out, "byteOffset", bv->byte_offset, 0, wd)) {
        tg3json_value_free(out);
        return 0;
    }
    if (bv->byte_stride > 0 && !tg3__json_set_int(out, "byteStride", bv->byte_stride)) {
        tg3json_value_free(out);
        return 0;
    }
    if (!tg3__serialize_int(out, "target", bv->target, 0, wd) ||
        !tg3__serialize_extras_ext(out, &bv->ext)) {
        tg3json_value_free(out);
        return 0;
    }
    return 1;
}

static int tg3__serialize_accessor(const tg3_accessor *acc, int wd, tg3json_value *out) {
    tg3json_value_init_object(out);
    if (!tg3__serialize_str(out, "name", acc->name) ||
        !tg3__serialize_uint64(out, "byteOffset", acc->byte_offset, 0, wd) ||
        !tg3__json_set_int(out, "componentType", acc->component_type) ||
        !tg3__json_set_int(out, "count", (int64_t)acc->count) ||
        !tg3__json_set_string(out, "type", tg3__accessor_type_to_string(acc->type)) ||
        !tg3__serialize_bool(out, "normalized", acc->normalized, 0, wd) ||
        !tg3__serialize_double_array(out, "min", acc->min_values, acc->min_values_count) ||
        !tg3__serialize_double_array(out, "max", acc->max_values, acc->max_values_count)) {
        tg3json_value_free(out);
        return 0;
    }
    if (acc->buffer_view >= 0 && !tg3__json_set_int(out, "bufferView", acc->buffer_view)) {
        tg3json_value_free(out);
        return 0;
    }
    if (acc->sparse.is_sparse) {
        tg3json_value sparse, indices, values;
        tg3json_value_init_object(&sparse);
        tg3json_value_init_object(&indices);
        tg3json_value_init_object(&values);
        if (!tg3__json_set_int(&sparse, "count", acc->sparse.count) ||
            !tg3__json_set_int(&indices, "bufferView", acc->sparse.indices.buffer_view) ||
            !tg3__json_set_int(&indices, "componentType", acc->sparse.indices.component_type) ||
            !tg3__serialize_uint64(&indices, "byteOffset", acc->sparse.indices.byte_offset, 0, wd) ||
            !tg3__serialize_extras_ext(&indices, &acc->sparse.indices.ext) ||
            !tg3__json_set_take(&sparse, "indices", &indices) ||
            !tg3__json_set_int(&values, "bufferView", acc->sparse.values.buffer_view) ||
            !tg3__serialize_uint64(&values, "byteOffset", acc->sparse.values.byte_offset, 0, wd) ||
            !tg3__serialize_extras_ext(&values, &acc->sparse.values.ext) ||
            !tg3__json_set_take(&sparse, "values", &values) ||
            !tg3__serialize_extras_ext(&sparse, &acc->sparse.ext) ||
            !tg3__json_set_take(out, "sparse", &sparse)) {
            tg3json_value_free(&indices);
            tg3json_value_free(&values);
            tg3json_value_free(&sparse);
            tg3json_value_free(out);
            return 0;
        }
    }
    if (!tg3__serialize_extras_ext(out, &acc->ext)) {
        tg3json_value_free(out);
        return 0;
    }
    return 1;
}

static int tg3__serialize_image(const tg3_image *img, int wd, int embed, tg3json_value *out) {
    (void)wd;
    (void)embed;
    tg3json_value_init_object(out);
    if (!tg3__serialize_str(out, "name", img->name) ||
        !tg3__serialize_str(out, "uri", img->uri) ||
        !tg3__serialize_str(out, "mimeType", img->mime_type) ||
        !tg3__serialize_extras_ext(out, &img->ext)) {
        tg3json_value_free(out);
        return 0;
    }
    if (img->buffer_view >= 0 && !tg3__json_set_int(out, "bufferView", img->buffer_view)) {
        tg3json_value_free(out);
        return 0;
    }
    return 1;
}

static int tg3__serialize_sampler(const tg3_sampler *s, int wd, tg3json_value *out) {
    tg3json_value_init_object(out);
    if (!tg3__serialize_str(out, "name", s->name) ||
        !tg3__serialize_int(out, "wrapS", s->wrap_s, TG3_TEXTURE_WRAP_REPEAT, wd) ||
        !tg3__serialize_int(out, "wrapT", s->wrap_t, TG3_TEXTURE_WRAP_REPEAT, wd) ||
        !tg3__serialize_extras_ext(out, &s->ext)) {
        tg3json_value_free(out);
        return 0;
    }
    if (s->min_filter >= 0 && !tg3__json_set_int(out, "minFilter", s->min_filter)) {
        tg3json_value_free(out);
        return 0;
    }
    if (s->mag_filter >= 0 && !tg3__json_set_int(out, "magFilter", s->mag_filter)) {
        tg3json_value_free(out);
        return 0;
    }
    return 1;
}

static int tg3__serialize_texture(const tg3_texture *t, int wd, tg3json_value *out) {
    (void)wd;
    tg3json_value_init_object(out);
    if (!tg3__serialize_str(out, "name", t->name) ||
        !tg3__serialize_extras_ext(out, &t->ext)) {
        tg3json_value_free(out);
        return 0;
    }
    if (t->sampler >= 0 && !tg3__json_set_int(out, "sampler", t->sampler)) {
        tg3json_value_free(out);
        return 0;
    }
    if (t->source >= 0 && !tg3__json_set_int(out, "source", t->source)) {
        tg3json_value_free(out);
        return 0;
    }
    return 1;
}

static int tg3__serialize_material(const tg3_material *m, int wd, tg3json_value *out) {
    tg3json_value pbr;
    int has_pbr = 0;
    const tg3_pbr_metallic_roughness *p = &m->pbr_metallic_roughness;
    tg3json_value_init_object(out);
    tg3json_value_init_object(&pbr);
    if (!tg3__serialize_str(out, "name", m->name)) goto fail;
    if (p->base_color_factor[0] != 1.0 || p->base_color_factor[1] != 1.0 ||
        p->base_color_factor[2] != 1.0 || p->base_color_factor[3] != 1.0 || wd) {
        if (!tg3__serialize_double_array(&pbr, "baseColorFactor", p->base_color_factor, 4)) goto fail;
        has_pbr = 1;
    }
    if (!tg3__serialize_double(&pbr, "metallicFactor", p->metallic_factor, 1.0, wd)) goto fail;
    if (tg3__fabs(p->metallic_factor - 1.0) > 1e-12 || wd) has_pbr = 1;
    if (!tg3__serialize_double(&pbr, "roughnessFactor", p->roughness_factor, 1.0, wd)) goto fail;
    if (tg3__fabs(p->roughness_factor - 1.0) > 1e-12 || wd) has_pbr = 1;
    if (p->base_color_texture.index >= 0) {
        if (!tg3__serialize_texture_info(&pbr, "baseColorTexture", &p->base_color_texture, wd)) goto fail;
        has_pbr = 1;
    }
    if (p->metallic_roughness_texture.index >= 0) {
        if (!tg3__serialize_texture_info(&pbr, "metallicRoughnessTexture", &p->metallic_roughness_texture, wd)) goto fail;
        has_pbr = 1;
    }
    if (!tg3__serialize_extras_ext(&pbr, &p->ext)) goto fail;
    if ((has_pbr || wd) && !tg3__json_set_take(out, "pbrMetallicRoughness", &pbr)) goto fail;
    if (!tg3__serialize_normal_texture_info(out, "normalTexture", &m->normal_texture, wd) ||
        !tg3__serialize_occlusion_texture_info(out, "occlusionTexture", &m->occlusion_texture, wd) ||
        !tg3__serialize_texture_info(out, "emissiveTexture", &m->emissive_texture, wd)) goto fail;
    if ((m->emissive_factor[0] != 0.0 || m->emissive_factor[1] != 0.0 ||
         m->emissive_factor[2] != 0.0 || wd) &&
        !tg3__serialize_double_array(out, "emissiveFactor", m->emissive_factor, 3)) goto fail;
    if (m->alpha_mode.data && !tg3__str_eq_cstr(&m->alpha_mode, "OPAQUE") &&
        !tg3__serialize_str(out, "alphaMode", m->alpha_mode)) goto fail;
    if (!tg3__serialize_double(out, "alphaCutoff", m->alpha_cutoff, 0.5, wd) ||
        !tg3__serialize_bool(out, "doubleSided", m->double_sided, 0, wd) ||
        !tg3__serialize_extras_ext(out, &m->ext)) goto fail;
    return 1;
fail:
    tg3json_value_free(&pbr);
    tg3json_value_free(out);
    return 0;
}

static int tg3__serialize_primitive(const tg3_primitive *p, int wd, tg3json_value *out) {
    tg3json_value attrs, targets;
    uint32_t i;
    tg3json_value_init_object(out);
    if (p->attributes && p->attributes_count > 0) {
        tg3json_value_init_object(&attrs);
        for (i = 0; i < p->attributes_count; ++i) {
            tg3json_value item;
            tg3json_value_init_int(&item, p->attributes[i].value);
            if (!tg3json_object_set_take_n(&attrs,
                                           p->attributes[i].key.data ? p->attributes[i].key.data : "",
                                           p->attributes[i].key.data ? p->attributes[i].key.len : 0,
                                           &item)) {
                tg3json_value_free(&item);
                tg3json_value_free(&attrs);
                goto fail;
            }
        }
        if (!tg3__json_set_take(out, "attributes", &attrs)) {
            tg3json_value_free(&attrs);
            goto fail;
        }
    }
    if (p->indices >= 0 && !tg3__json_set_int(out, "indices", p->indices)) goto fail;
    if (p->material >= 0 && !tg3__json_set_int(out, "material", p->material)) goto fail;
    if (!tg3__serialize_int(out, "mode", p->mode, TG3_MODE_TRIANGLES, wd)) goto fail;
    if (p->targets && p->targets_count > 0) {
        uint32_t t;
        tg3json_value_init_array(&targets);
        for (t = 0; t < p->targets_count; ++t) {
            tg3json_value tgt;
            uint32_t acount = p->target_attribute_counts ? p->target_attribute_counts[t] : 0;
            tg3json_value_init_object(&tgt);
            for (i = 0; i < acount; ++i) {
                tg3json_value item;
                tg3json_value_init_int(&item, p->targets[t][i].value);
                if (!tg3json_object_set_take_n(&tgt,
                                               p->targets[t][i].key.data ? p->targets[t][i].key.data : "",
                                               p->targets[t][i].key.data ? p->targets[t][i].key.len : 0,
                                               &item)) {
                    tg3json_value_free(&item);
                    tg3json_value_free(&tgt);
                    tg3json_value_free(&targets);
                    goto fail;
                }
            }
            if (!tg3__json_push_take(&targets, &tgt)) {
                tg3json_value_free(&tgt);
                tg3json_value_free(&targets);
                goto fail;
            }
        }
        if (!tg3__json_set_take(out, "targets", &targets)) {
            tg3json_value_free(&targets);
            goto fail;
        }
    }
    if (!tg3__serialize_extras_ext(out, &p->ext)) goto fail;
    return 1;
fail:
    tg3json_value_free(out);
    return 0;
}

static int tg3__serialize_mesh(const tg3_mesh *m, int wd, tg3json_value *out) {
    uint32_t i;
    tg3json_value prims;
    tg3json_value_init_object(out);
    if (!tg3__serialize_str(out, "name", m->name)) goto fail;
    if (m->primitives && m->primitives_count > 0) {
        tg3json_value_init_array(&prims);
        for (i = 0; i < m->primitives_count; ++i) {
            tg3json_value prim;
            if (!tg3__serialize_primitive(&m->primitives[i], wd, &prim) ||
                !tg3__json_push_take(&prims, &prim)) {
                tg3json_value_free(&prim);
                tg3json_value_free(&prims);
                goto fail;
            }
        }
        if (!tg3__json_set_take(out, "primitives", &prims)) {
            tg3json_value_free(&prims);
            goto fail;
        }
    }
    if (!tg3__serialize_double_array(out, "weights", m->weights, m->weights_count) ||
        !tg3__serialize_extras_ext(out, &m->ext)) goto fail;
    return 1;
fail:
    tg3json_value_free(out);
    return 0;
}

static int tg3__serialize_node(const tg3_node *n, int wd, tg3json_value *out) {
    tg3json_value *exts = NULL;
    tg3json_value tmp;
    int has_t, has_r, has_s;
    tg3json_value_init_object(out);
    if (!tg3__serialize_str(out, "name", n->name) ||
        !tg3__serialize_int_array(out, "children", n->children, n->children_count)) goto fail;
    if (n->camera >= 0 && !tg3__json_set_int(out, "camera", n->camera)) goto fail;
    if (n->skin >= 0 && !tg3__json_set_int(out, "skin", n->skin)) goto fail;
    if (n->mesh >= 0 && !tg3__json_set_int(out, "mesh", n->mesh)) goto fail;
    if (n->has_matrix) {
        if (!tg3__serialize_double_array(out, "matrix", n->matrix, 16)) goto fail;
    } else {
        has_t = (n->translation[0] != 0.0 || n->translation[1] != 0.0 || n->translation[2] != 0.0);
        has_r = (n->rotation[0] != 0.0 || n->rotation[1] != 0.0 || n->rotation[2] != 0.0 || n->rotation[3] != 1.0);
        has_s = (n->scale[0] != 1.0 || n->scale[1] != 1.0 || n->scale[2] != 1.0);
        if ((has_t || wd) && !tg3__serialize_double_array(out, "translation", n->translation, 3)) goto fail;
        if ((has_r || wd) && !tg3__serialize_double_array(out, "rotation", n->rotation, 4)) goto fail;
        if ((has_s || wd) && !tg3__serialize_double_array(out, "scale", n->scale, 3)) goto fail;
    }
    if (!tg3__serialize_double_array(out, "weights", n->weights, n->weights_count) ||
        !tg3__serialize_extras_ext(out, &n->ext)) goto fail;
    if (n->light >= 0 || n->emitter >= 0 || (n->lods && n->lods_count > 0)) {
        if (!tg3__json_ensure_object(out, "extensions", &exts)) goto fail;
        if (n->light >= 0) {
            tg3json_value_init_object(&tmp);
            if (!tg3__json_set_int(&tmp, "light", n->light) ||
                !tg3__json_set_take(exts, "KHR_lights_punctual", &tmp)) {
                tg3json_value_free(&tmp);
                goto fail;
            }
        }
        if (n->emitter >= 0) {
            tg3json_value_init_object(&tmp);
            if (!tg3__json_set_int(&tmp, "emitter", n->emitter) ||
                !tg3__json_set_take(exts, "KHR_audio", &tmp)) {
                tg3json_value_free(&tmp);
                goto fail;
            }
        }
        if (n->lods && n->lods_count > 0) {
            tg3json_value_init_object(&tmp);
            if (!tg3__serialize_int_array(&tmp, "ids", n->lods, n->lods_count) ||
                !tg3__json_set_take(exts, "MSFT_lod", &tmp)) {
                tg3json_value_free(&tmp);
                goto fail;
            }
        }
    }
    return 1;
fail:
    tg3json_value_free(out);
    return 0;
}

static int tg3__serialize_skin(const tg3_skin *s, int wd, tg3json_value *out) {
    (void)wd;
    tg3json_value_init_object(out);
    if (!tg3__serialize_str(out, "name", s->name) ||
        !tg3__serialize_int_array(out, "joints", s->joints, s->joints_count) ||
        !tg3__serialize_extras_ext(out, &s->ext)) {
        tg3json_value_free(out);
        return 0;
    }
    if (s->inverse_bind_matrices >= 0 &&
        !tg3__json_set_int(out, "inverseBindMatrices", s->inverse_bind_matrices)) {
        tg3json_value_free(out);
        return 0;
    }
    if (s->skeleton >= 0 && !tg3__json_set_int(out, "skeleton", s->skeleton)) {
        tg3json_value_free(out);
        return 0;
    }
    return 1;
}

static int tg3__serialize_animation(const tg3_animation *a, int wd, tg3json_value *out) {
    uint32_t i;
    tg3json_value channels, samplers;
    (void)wd;
    tg3json_value_init_object(out);
    if (!tg3__serialize_str(out, "name", a->name)) goto fail;
    if (a->channels && a->channels_count > 0) {
        tg3json_value_init_array(&channels);
        for (i = 0; i < a->channels_count; ++i) {
            tg3json_value ch, tgt;
            tg3json_value_init_object(&ch);
            tg3json_value_init_object(&tgt);
            if (a->channels[i].target.node >= 0 &&
                !tg3__json_set_int(&tgt, "node", a->channels[i].target.node)) {
                tg3json_value_free(&tgt);
                tg3json_value_free(&ch);
                tg3json_value_free(&channels);
                goto fail;
            }
            if (!tg3__json_set_int(&ch, "sampler", a->channels[i].sampler) ||
                !tg3__serialize_str(&tgt, "path", a->channels[i].target.path) ||
                !tg3__serialize_extras_ext(&tgt, &a->channels[i].target.ext) ||
                !tg3__json_set_take(&ch, "target", &tgt) ||
                !tg3__serialize_extras_ext(&ch, &a->channels[i].ext) ||
                !tg3__json_push_take(&channels, &ch)) {
                tg3json_value_free(&tgt);
                tg3json_value_free(&ch);
                tg3json_value_free(&channels);
                goto fail;
            }
        }
        if (!tg3__json_set_take(out, "channels", &channels)) {
            tg3json_value_free(&channels);
            goto fail;
        }
    }
    if (a->samplers && a->samplers_count > 0) {
        tg3json_value_init_array(&samplers);
        for (i = 0; i < a->samplers_count; ++i) {
            tg3json_value s;
            tg3json_value_init_object(&s);
            if (!tg3__json_set_int(&s, "input", a->samplers[i].input) ||
                !tg3__json_set_int(&s, "output", a->samplers[i].output) ||
                !tg3__serialize_str(&s, "interpolation", a->samplers[i].interpolation) ||
                !tg3__serialize_extras_ext(&s, &a->samplers[i].ext) ||
                !tg3__json_push_take(&samplers, &s)) {
                tg3json_value_free(&s);
                tg3json_value_free(&samplers);
                goto fail;
            }
        }
        if (!tg3__json_set_take(out, "samplers", &samplers)) {
            tg3json_value_free(&samplers);
            goto fail;
        }
    }
    if (!tg3__serialize_extras_ext(out, &a->ext)) goto fail;
    return 1;
fail:
    tg3json_value_free(out);
    return 0;
}

static int tg3__serialize_camera(const tg3_camera *c, int wd, tg3json_value *out) {
    tg3json_value tmp;
    (void)wd;
    tg3json_value_init_object(out);
    if (!tg3__serialize_str(out, "name", c->name) ||
        !tg3__serialize_str(out, "type", c->type)) goto fail;
    if (c->type.data && tg3_str_equals_cstr(c->type, "perspective")) {
        tg3json_value_init_object(&tmp);
        if ((c->perspective.aspect_ratio > 0.0 &&
             !tg3__json_set_real(&tmp, "aspectRatio", c->perspective.aspect_ratio)) ||
            !tg3__json_set_real(&tmp, "yfov", c->perspective.yfov) ||
            (c->perspective.zfar > 0.0 &&
             !tg3__json_set_real(&tmp, "zfar", c->perspective.zfar)) ||
            !tg3__json_set_real(&tmp, "znear", c->perspective.znear) ||
            !tg3__serialize_extras_ext(&tmp, &c->perspective.ext) ||
            !tg3__json_set_take(out, "perspective", &tmp)) {
            tg3json_value_free(&tmp);
            goto fail;
        }
    } else if (c->type.data && tg3_str_equals_cstr(c->type, "orthographic")) {
        tg3json_value_init_object(&tmp);
        if (!tg3__json_set_real(&tmp, "xmag", c->orthographic.xmag) ||
            !tg3__json_set_real(&tmp, "ymag", c->orthographic.ymag) ||
            !tg3__json_set_real(&tmp, "zfar", c->orthographic.zfar) ||
            !tg3__json_set_real(&tmp, "znear", c->orthographic.znear) ||
            !tg3__serialize_extras_ext(&tmp, &c->orthographic.ext) ||
            !tg3__json_set_take(out, "orthographic", &tmp)) {
            tg3json_value_free(&tmp);
            goto fail;
        }
    }
    if (!tg3__serialize_extras_ext(out, &c->ext)) goto fail;
    return 1;
fail:
    tg3json_value_free(out);
    return 0;
}

static int tg3__serialize_scene(const tg3_scene *s, int wd, tg3json_value *out) {
    (void)wd;
    tg3json_value_init_object(out);
    if (!tg3__serialize_str(out, "name", s->name) ||
        !tg3__serialize_int_array(out, "nodes", s->nodes, s->nodes_count) ||
        !tg3__serialize_extras_ext(out, &s->ext)) {
        tg3json_value_free(out);
        return 0;
    }
    return 1;
}

static int tg3__serialize_light(const tg3_light *l, int wd, tg3json_value *out) {
    tg3json_value spot;
    tg3json_value_init_object(out);
    if (!tg3__serialize_str(out, "name", l->name) ||
        !tg3__serialize_str(out, "type", l->type) ||
        !tg3__serialize_double(out, "intensity", l->intensity, 1.0, wd) ||
        !tg3__serialize_double(out, "range", l->range, 0.0, wd)) goto fail;
    if ((l->color[0] != 1.0 || l->color[1] != 1.0 || l->color[2] != 1.0 || wd) &&
        !tg3__serialize_double_array(out, "color", l->color, 3)) goto fail;
    if (l->type.data && tg3_str_equals_cstr(l->type, "spot")) {
        tg3json_value_init_object(&spot);
        if (!tg3__serialize_double(&spot, "innerConeAngle", l->spot.inner_cone_angle, 0.0, wd) ||
            !tg3__serialize_double(&spot, "outerConeAngle", l->spot.outer_cone_angle, 0.7853981634, wd) ||
            !tg3__serialize_extras_ext(&spot, &l->spot.ext) ||
            !tg3__json_set_take(out, "spot", &spot)) {
            tg3json_value_free(&spot);
            goto fail;
        }
    }
    if (!tg3__serialize_extras_ext(out, &l->ext)) goto fail;
    return 1;
fail:
    tg3json_value_free(out);
    return 0;
}

static int tg3__serialize_file(const tg3_file *f, int wd, tg3json_value *out) {
    (void)wd;
    tg3json_value_init_object(out);
    if (!tg3__serialize_str(out, "uri", f->uri) ||
        !tg3__serialize_str(out, "mimeType", f->mime_type) ||
        !tg3__serialize_extras_ext(out, &f->ext)) goto fail;
    return 1;
fail:
    tg3json_value_free(out);
    return 0;
}

static int tg3__serialize_model(const tg3_model *model, int wd,
                                int embed_images, int embed_buffers,
                                tg3json_value *out) {
    tg3json_value asset, arr, item, lights_ext, lights, *exts;
    uint32_t i;
    tg3json_value_init_object(out);
    if (!tg3__serialize_asset(&model->asset, wd, &asset) ||
        !tg3__json_set_take(out, "asset", &asset)) goto fail;
    if (model->default_scene >= 0 && !tg3__json_set_int(out, "scene", model->default_scene)) goto fail;
    if (!tg3__serialize_string_array(out, "extensionsUsed", model->extensions_used, model->extensions_used_count) ||
        !tg3__serialize_string_array(out, "extensionsRequired", model->extensions_required, model->extensions_required_count) ||
        !tg3__serialize_int_array(out, "thumbnails", model->thumbnails, model->thumbnails_count)) goto fail;

#define TG3__SERIALIZE_ARRAY_FIELD(json_key, arr_ptr, arr_count, fn, ...) \
    do { \
        if ((arr_ptr) && (arr_count) > 0) { \
            tg3json_value_init_array(&arr); \
            for (i = 0; i < (arr_count); ++i) { \
                tg3json_value_init_null(&item); \
                if (!fn(&(arr_ptr)[i], __VA_ARGS__, &item) || !tg3__json_push_take(&arr, &item)) { \
                    tg3json_value_free(&item); \
                    tg3json_value_free(&arr); \
                    goto fail; \
                } \
            } \
            if (!tg3__json_set_take(out, json_key, &arr)) { \
                tg3json_value_free(&arr); \
                goto fail; \
            } \
        } \
    } while (0)

    TG3__SERIALIZE_ARRAY_FIELD("buffers", model->buffers, model->buffers_count, tg3__serialize_buffer, wd, embed_buffers);
    TG3__SERIALIZE_ARRAY_FIELD("bufferViews", model->buffer_views, model->buffer_views_count, tg3__serialize_buffer_view, wd);
    TG3__SERIALIZE_ARRAY_FIELD("accessors", model->accessors, model->accessors_count, tg3__serialize_accessor, wd);
    TG3__SERIALIZE_ARRAY_FIELD("meshes", model->meshes, model->meshes_count, tg3__serialize_mesh, wd);
    TG3__SERIALIZE_ARRAY_FIELD("nodes", model->nodes, model->nodes_count, tg3__serialize_node, wd);
    TG3__SERIALIZE_ARRAY_FIELD("materials", model->materials, model->materials_count, tg3__serialize_material, wd);
    TG3__SERIALIZE_ARRAY_FIELD("textures", model->textures, model->textures_count, tg3__serialize_texture, wd);
    TG3__SERIALIZE_ARRAY_FIELD("samplers", model->samplers, model->samplers_count, tg3__serialize_sampler, wd);
    TG3__SERIALIZE_ARRAY_FIELD("images", model->images, model->images_count, tg3__serialize_image, wd, embed_images);
    TG3__SERIALIZE_ARRAY_FIELD("skins", model->skins, model->skins_count, tg3__serialize_skin, wd);
    TG3__SERIALIZE_ARRAY_FIELD("animations", model->animations, model->animations_count, tg3__serialize_animation, wd);
    TG3__SERIALIZE_ARRAY_FIELD("cameras", model->cameras, model->cameras_count, tg3__serialize_camera, wd);
    TG3__SERIALIZE_ARRAY_FIELD("scenes", model->scenes, model->scenes_count, tg3__serialize_scene, wd);
    TG3__SERIALIZE_ARRAY_FIELD("files", model->files, model->files_count, tg3__serialize_file, wd);

#undef TG3__SERIALIZE_ARRAY_FIELD

    if (model->lights && model->lights_count > 0) {
        tg3json_value_init_object(&lights_ext);
        tg3json_value_init_array(&lights);
        for (i = 0; i < model->lights_count; ++i) {
            tg3json_value_init_null(&item);
            if (!tg3__serialize_light(&model->lights[i], wd, &item) ||
                !tg3__json_push_take(&lights, &item)) {
                tg3json_value_free(&item);
                tg3json_value_free(&lights);
                tg3json_value_free(&lights_ext);
                goto fail;
            }
        }
        if (!tg3__json_set_take(&lights_ext, "lights", &lights) ||
            !tg3__json_ensure_object(out, "extensions", &exts) ||
            !tg3__json_set_take(exts, "KHR_lights_punctual", &lights_ext)) {
            tg3json_value_free(&lights);
            tg3json_value_free(&lights_ext);
            goto fail;
        }
    }
    if (!tg3__serialize_extras_ext(out, &model->ext)) goto fail;
    return 1;
fail:
    tg3json_value_free(out);
    return 0;
}

TINYGLTF3_API tg3_error_code tg3_write_to_memory(const tg3_model *model, tg3_error_stack *errors,
                                                 uint8_t **out_data, uint64_t *out_size,
                                                 const tg3_write_options *options) {
    tg3_write_options default_opts;
    tg3json_value root;
    char *json_str;
    size_t json_len;
    if (out_data) *out_data = NULL;
    if (out_size) *out_size = 0;
    if (!model || !out_data || !out_size) return TG3_ERR_WRITE_FAILED;
    if (!options) {
        tg3_write_options_init(&default_opts);
        options = &default_opts;
    }
    if (!tg3__serialize_model(model, options->serialize_defaults,
                              options->embed_images, options->embed_buffers, &root)) {
        tg3__error_push(errors, TG3_SEVERITY_ERROR, TG3_ERR_OUT_OF_MEMORY,
                        "Failed to serialize model to JSON tree", NULL, -1);
        return TG3_ERR_OUT_OF_MEMORY;
    }
    json_str = options->pretty_print
        ? tg3json_stringify_pretty(&root, 2, &json_len)
        : tg3json_stringify(&root, &json_len);
    tg3json_value_free(&root);
    if (!json_str) {
        tg3__error_push(errors, TG3_SEVERITY_ERROR, TG3_ERR_OUT_OF_MEMORY,
                        "Failed to stringify JSON output", NULL, -1);
        return TG3_ERR_OUT_OF_MEMORY;
    }
    if (options->write_binary) {
        tg3__glb_frame f;
        uint64_t total = 0;
        uint64_t i;
        const uint8_t *bin_data = NULL;
        uint64_t bin_len = 0;
        uint8_t *glb;
        if (model->buffers_count > 0 && model->buffers && model->buffers[0].data.data) {
            bin_data = model->buffers[0].data.data;
            bin_len = model->buffers[0].data.count;
        }
        if (!tg3__glb_layout((uint64_t)json_len, bin_len, options->write_glb_64bit ? 1 : 0,
                             &f, &total) ||
            total > (uint64_t)SIZE_MAX) {
            TINYGLTF3_FREE(json_str);
            tg3__error_push(errors, TG3_SEVERITY_ERROR, TG3_ERR_WRITE_FAILED,
                            options->write_glb_64bit
                                ? "GLB output size overflows"
                                : "GLB output exceeds 4 GiB (set write_glb_64bit for glTF 2.1 GLB)",
                            NULL, -1);
            return TG3_ERR_WRITE_FAILED;
        }
        glb = (uint8_t *)TINYGLTF3_MALLOC((size_t)total);
        if (!glb) {
            TINYGLTF3_FREE(json_str);
            tg3__error_push(errors, TG3_SEVERITY_ERROR, TG3_ERR_OUT_OF_MEMORY,
                            "OOM allocating GLB output", NULL, -1);
            return TG3_ERR_OUT_OF_MEMORY;
        }
        tg3__glb_write_headers(glb, &f, total);
        TINYGLTF3_MEMCPY(glb + f.json_off, json_str, json_len);
        for (i = (uint64_t)json_len; i < f.json_len; ++i) glb[f.json_off + i] = ' ';
        if (f.has_bin) {
            TINYGLTF3_MEMCPY(glb + f.bin_off, bin_data, (size_t)bin_len);
            for (i = bin_len; i < f.bin_len; ++i) glb[f.bin_off + i] = 0;
        }
        TINYGLTF3_FREE(json_str);
        *out_data = glb;
        *out_size = total;
        return TG3_OK;
    } else {
        uint8_t *data = (uint8_t *)TINYGLTF3_MALLOC(json_len);
        if (!data) {
            TINYGLTF3_FREE(json_str);
            tg3__error_push(errors, TG3_SEVERITY_ERROR, TG3_ERR_OUT_OF_MEMORY,
                            "OOM allocating JSON output", NULL, -1);
            return TG3_ERR_OUT_OF_MEMORY;
        }
        TINYGLTF3_MEMCPY(data, json_str, json_len);
        TINYGLTF3_FREE(json_str);
        *out_data = data;
        *out_size = (uint64_t)json_len;
        return TG3_OK;
    }
}

TINYGLTF3_API tg3_error_code tg3_write_to_file(const tg3_model *model, tg3_error_stack *errors,
                                               const char *filename, uint32_t filename_len,
                                               const tg3_write_options *options) {
    tg3_write_options opts;
    uint8_t *data = NULL;
    uint64_t size = 0;
    tg3_error_code err;
    int32_t ok;
    if (options) opts = *options;
    else tg3_write_options_init(&opts);
#if defined(TINYGLTF3_ENABLE_FS) && !defined(TINYGLTF3_NO_STDLIB)
    tg3__set_default_fs(&opts.fs);
#endif
    if (!opts.fs.write_file) {
        tg3__error_push(errors, TG3_SEVERITY_ERROR, TG3_ERR_FS_NOT_AVAILABLE,
                        "No filesystem write callback", NULL, -1);
        return TG3_ERR_FS_NOT_AVAILABLE;
    }
    err = tg3_write_to_memory(model, errors, &data, &size, &opts);
    if (err != TG3_OK) return err;
    ok = opts.fs.write_file(filename, filename_len, data, size, opts.fs.user_data);
    TINYGLTF3_FREE(data);
    if (!ok) {
        tg3__error_push(errors, TG3_SEVERITY_ERROR, TG3_ERR_FILE_WRITE,
                        "Failed to write file", NULL, -1);
        return TG3_ERR_FILE_WRITE;
    }
    return TG3_OK;
}

TINYGLTF3_API void tg3_write_free(uint8_t *data, const tg3_write_options *options) {
    (void)options;
    TINYGLTF3_FREE(data);
}

TINYGLTF3_API tg3_writer *tg3_writer_create(tg3_write_chunk_fn chunk_fn, void *user_data,
                                            const tg3_write_options *options) {
    tg3_writer *w = (tg3_writer *)TINYGLTF3_MALLOC(sizeof(tg3_writer));
    if (!w) return NULL;
    TINYGLTF3_MEMSET(w, 0, sizeof(*w));
    w->chunk_fn = chunk_fn;
    w->user_data = user_data;
    if (options) w->options = *options;
    else tg3_write_options_init(&w->options);
    tg3json_value_init_object(&w->root);
    return w;
}

TINYGLTF3_API tg3_error_code tg3_writer_begin(tg3_writer *w, const tg3_asset *asset) {
    tg3json_value asset_json;
    if (!w || !asset) return TG3_ERR_WRITE_FAILED;
    tg3json_value_init_null(&asset_json);
    if (!tg3__serialize_asset(asset, w->options.serialize_defaults, &asset_json) ||
        !tg3__json_set_take(&w->root, "asset", &asset_json)) {
        tg3json_value_free(&asset_json);
        return TG3_ERR_OUT_OF_MEMORY;
    }
    w->begun = 1;
    return TG3_OK;
}

static tg3_error_code tg3__writer_add_item(tg3_writer *w, const char *json_key, const tg3json_value *item) {
    tg3json_value *arr = NULL;
    if (!w || !w->begun) return TG3_ERR_WRITE_FAILED;
    if (!tg3__json_ensure_array(&w->root, json_key, &arr) ||
        !tg3json_array_append_copy(arr, item)) {
        return TG3_ERR_OUT_OF_MEMORY;
    }
    return TG3_OK;
}

#define TG3__WRITER_ADD_IMPL(name, Type, json_key, serialize_fn, ...) \
    TINYGLTF3_API tg3_error_code tg3_writer_add_##name(tg3_writer *w, const Type *item) { \
        tg3json_value tmp; \
        if (!item) return TG3_ERR_WRITE_FAILED; \
        if (!serialize_fn(item, w->options.serialize_defaults, __VA_ARGS__, &tmp)) return TG3_ERR_OUT_OF_MEMORY; \
        { tg3_error_code err = tg3__writer_add_item(w, json_key, &tmp); tg3json_value_free(&tmp); return err; } \
    }

#define TG3__WRITER_ADD_SIMPLE(name, Type, json_key, serialize_fn) \
    TINYGLTF3_API tg3_error_code tg3_writer_add_##name(tg3_writer *w, const Type *item) { \
        tg3json_value tmp; \
        if (!item) return TG3_ERR_WRITE_FAILED; \
        if (!serialize_fn(item, w->options.serialize_defaults, &tmp)) return TG3_ERR_OUT_OF_MEMORY; \
        { tg3_error_code err = tg3__writer_add_item(w, json_key, &tmp); tg3json_value_free(&tmp); return err; } \
    }

TG3__WRITER_ADD_IMPL(buffer, tg3_buffer, "buffers", tg3__serialize_buffer, w->options.embed_buffers)
TG3__WRITER_ADD_SIMPLE(buffer_view, tg3_buffer_view, "bufferViews", tg3__serialize_buffer_view)
TG3__WRITER_ADD_SIMPLE(accessor, tg3_accessor, "accessors", tg3__serialize_accessor)
TG3__WRITER_ADD_SIMPLE(mesh, tg3_mesh, "meshes", tg3__serialize_mesh)
TG3__WRITER_ADD_SIMPLE(node, tg3_node, "nodes", tg3__serialize_node)
TG3__WRITER_ADD_SIMPLE(material, tg3_material, "materials", tg3__serialize_material)
TG3__WRITER_ADD_SIMPLE(texture, tg3_texture, "textures", tg3__serialize_texture)
TG3__WRITER_ADD_IMPL(image, tg3_image, "images", tg3__serialize_image, w->options.embed_images)
TG3__WRITER_ADD_SIMPLE(sampler, tg3_sampler, "samplers", tg3__serialize_sampler)
TG3__WRITER_ADD_SIMPLE(animation, tg3_animation, "animations", tg3__serialize_animation)
TG3__WRITER_ADD_SIMPLE(skin, tg3_skin, "skins", tg3__serialize_skin)
TG3__WRITER_ADD_SIMPLE(camera, tg3_camera, "cameras", tg3__serialize_camera)
TG3__WRITER_ADD_SIMPLE(scene, tg3_scene, "scenes", tg3__serialize_scene)
TG3__WRITER_ADD_SIMPLE(light, tg3_light, "lights", tg3__serialize_light)

#undef TG3__WRITER_ADD_IMPL
#undef TG3__WRITER_ADD_SIMPLE

TINYGLTF3_API tg3_error_code tg3_writer_end(tg3_writer *w) {
    char *json_str;
    size_t json_len;
    int32_t ok;
    if (!w || !w->begun || !w->chunk_fn) return TG3_ERR_WRITE_FAILED;
    json_str = w->options.pretty_print
        ? tg3json_stringify_pretty(&w->root, 2, &json_len)
        : tg3json_stringify(&w->root, &json_len);
    if (!json_str) return TG3_ERR_OUT_OF_MEMORY;
    ok = w->chunk_fn((const uint8_t *)json_str, (uint64_t)json_len, w->user_data);
    TINYGLTF3_FREE(json_str);
    return ok ? TG3_OK : TG3_ERR_WRITE_FAILED;
}

TINYGLTF3_API void tg3_writer_destroy(tg3_writer *w) {
    if (!w) return;
    tg3json_value_free(&w->root);
    TINYGLTF3_FREE(w);
}


/* ======================================================================
 * Asset mirroring: tg3_mirror_model_x
 *
 * Reflection across the asset X axis, R = diag(-1, 1, 1, 1). Rather than
 * dropping a negative scale on a root (which flips culling and normals), the
 * reflection is baked into geometry, node transforms, skin data and animation
 * values:
 *
 *   - node local transform L becomes R * L * R, so every world matrix is the
 *     reflection-conjugate of the original (W' = R W R),
 *   - vertex positions are reflected in mesh-local space (p -> R p),
 *   - triangle winding is reversed so front faces stay front,
 *   - normals are reflected with R (R is orthogonal, so R^-T = R),
 *   - tangents have xyz reflected with R and w negated (winding flip and
 *     det(R) = -1 both change handedness),
 *   - inverse bind matrices become R * IBM * R, joint order is preserved,
 *   - animation translations are mapped by diag(-1,1,1), rotations (and their
 *     CUBICSPLINE tangents) by diag(1,-1,-1,1) -- i.e. (x,y,z,w) -> (x,-y,-z,w),
 *     the conjugation of the quaternion -- scale/weights are unchanged; the
 *     same linear map is applied to every element with no renormalisation and
 *     no per-key sign flips.
 *
 * The destination model owns its data in a fresh arena; the source is not
 * mutated or referenced. Compressed geometry (KHR_draco_mesh_compression /
 * EXT_meshopt_compression) and structures that cannot be faithfully reflected
 * are rejected.
 * ====================================================================== */

#define TG3__MIR_K_IDENTITY 0
#define TG3__MIR_K_VEC3 1
#define TG3__MIR_K_TANG 2
#define TG3__MIR_K_QUAT 3
#define TG3__MIR_K_MAT4 4
#define TG3__MIR_K_INDEX 5

typedef struct tg3__mctx {
    tg3_arena      *arena;
    tg3_error_stack *errors;
    tg3_error_code  code;
    int32_t         failed;
} tg3__mctx;

/* One derived (rebuilt) accessor. `flags` uses bit 0 for winding pairing. */
typedef struct tg3__m_entry {
    int32_t  src_acc;
    int32_t  kind;
    int32_t  flags;
    int32_t  dst_acc;   /* assigned destination accessor index */
    uint64_t count;
    uint64_t offset;    /* byte offset in the flat destination buffer */
    uint32_t elem_bytes;
} tg3__m_entry;

typedef struct tg3__m_rawview {
    int32_t  kind;      /* 0 = image, 1 = audio source */
    int32_t  src_idx;
    int32_t  src_bv;
    uint64_t offset;
    uint64_t size;
} tg3__m_rawview;

typedef struct tg3__mir_wctx {
    tg3__mctx        m;
    const tg3_model *src;
    tg3_model       *dst;
    int32_t         *cache;      /* src_acc * KINDS * 2 -> dst acc or -1 */
    uint32_t         cache_len;
    tg3__m_entry    *entries;
    uint32_t         entries_count;
    uint32_t         entries_cap;
    uint32_t         acc_cap;
    uint32_t         bv_cap;
    uint32_t         new_acc;
    uint32_t         new_bv;
    uint64_t         bytes_used;
    uint64_t         bytes_cap;
    uint8_t         *buf;        /* destination flat buffer (owned by dst model) */
    /* Non-accessor bufferViews (image / audio payloads) copied verbatim. */
    tg3__m_rawview  *raws;
    uint32_t         raws_count;
    uint32_t         raws_cap;
} tg3__mir_wctx;

static void tg3__m_failf(tg3__mctx *c, tg3_error_code code, const char *path,
                         const char *fmt, ...) {
    char buf[1024];
    int n;
    va_list ap;
    if (!c) return;
    if (c->failed) return;
    c->failed = 1;
    if (c->code == TG3_OK) c->code = code;
    va_start(ap, fmt);
    n = tg3__vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    if (n < 0) n = 0;
    if ((size_t)n >= sizeof(buf)) n = (size_t)sizeof(buf) - 1u;
    tg3__error_pushf(c->errors, c->arena, TG3_SEVERITY_ERROR, code, path, "%s", buf);
}

static void *tg3__m_alloc(tg3__mctx *c, size_t n) {
    void *p;
    if (n == 0) return NULL;
    p = tg3__arena_alloc(c->arena, n);
    if (!p) {
        c->failed = 1;
        if (c->code == TG3_OK) c->code = TG3_ERR_OUT_OF_MEMORY;
        tg3__error_push(c->errors, TG3_SEVERITY_ERROR, TG3_ERR_OUT_OF_MEMORY,
                        "out of memory while mirroring model", NULL, -1);
    }
    return p;
}

static tg3_str tg3__m_str(tg3__mctx *c, tg3_str s) {
    tg3_str o;
    o.data = NULL;
    o.len = 0;
    if (!s.data || s.len == 0) return o;
    {
        char *d = (char *)tg3__m_alloc(c, (size_t)s.len + 1u);
        if (!d) return o;
        TINYGLTF3_MEMCPY(d, s.data, s.len);
        d[s.len] = '\0';
        o.data = d;
        o.len = s.len;
    }
    return o;
}

static const double *tg3__m_f64(tg3__mctx *c, const double *s, uint32_t n) {
    double *o;
    if (!s || n == 0) return NULL;
    o = (double *)tg3__m_alloc(c, (size_t)n * sizeof(double));
    if (!o) return NULL;
    TINYGLTF3_MEMCPY(o, s, (size_t)n * sizeof(double));
    return o;
}

static const int32_t *tg3__m_i32(tg3__mctx *c, const int32_t *s, uint32_t n) {
    int32_t *o;
    if (!s || n == 0) return NULL;
    o = (int32_t *)tg3__m_alloc(c, (size_t)n * sizeof(int32_t));
    if (!o) return NULL;
    TINYGLTF3_MEMCPY(o, s, (size_t)n * sizeof(int32_t));
    return o;
}

static const tg3_str *tg3__m_strs(tg3__mctx *c, const tg3_str *s, uint32_t n) {
    tg3_str *o;
    uint32_t i;
    if (!s || n == 0) return NULL;
    o = (tg3_str *)tg3__m_alloc(c, (size_t)n * sizeof(tg3_str));
    if (!o) return NULL;
    for (i = 0; i < n; ++i) o[i] = tg3__m_str(c, s[i]);
    return o;
}

static tg3_value tg3__m_value(tg3__mctx *c, const tg3_value *v);

static tg3_extras_ext tg3__m_ext(tg3__mctx *c, const tg3_extras_ext *e) {
    tg3_extras_ext o;
    uint32_t i;
    TINYGLTF3_MEMSET(&o, 0, sizeof(o));
    if (!e) return o;
    o.extras_json = tg3__m_str(c, e->extras_json);
    o.extensions_json = tg3__m_str(c, e->extensions_json);
    o.id = tg3__m_str(c, e->id);
    if (e->extras) {
        tg3_value *ev = (tg3_value *)tg3__m_alloc(c, sizeof(tg3_value));
        if (ev) {
            *ev = tg3__m_value(c, e->extras);
            o.extras = ev;
        }
    }
    if (e->extensions && e->extensions_count > 0) {
        tg3_extension *x = (tg3_extension *)tg3__m_alloc(
            c, (size_t)e->extensions_count * sizeof(tg3_extension));
        if (x) {
            for (i = 0; i < e->extensions_count; ++i) {
                x[i].name = tg3__m_str(c, e->extensions[i].name);
                x[i].value = tg3__m_value(c, &e->extensions[i].value);
            }
            o.extensions = x;
            o.extensions_count = e->extensions_count;
        }
    }
    return o;
}

static tg3_value tg3__m_value(tg3__mctx *c, const tg3_value *v) {
    tg3_value o;
    uint32_t i;
    TINYGLTF3_MEMSET(&o, 0, sizeof(o));
    if (!v) { o.type = TG3_VALUE_NULL; return o; }
    o.type = v->type;
    switch (v->type) {
        case TG3_VALUE_BOOL: o.bool_val = v->bool_val; break;
        case TG3_VALUE_INT: o.int_val = v->int_val; break;
        case TG3_VALUE_REAL: o.real_val = v->real_val; break;
        case TG3_VALUE_STRING: o.string_val = tg3__m_str(c, v->string_val); break;
        case TG3_VALUE_ARRAY:
            if (v->array_count > 0 && v->array_data) {
                tg3_value *a = (tg3_value *)tg3__m_alloc(
                    c, (size_t)v->array_count * sizeof(tg3_value));
                if (a) {
                    for (i = 0; i < v->array_count; ++i) a[i] = tg3__m_value(c, &v->array_data[i]);
                    o.array_data = a;
                    o.array_count = v->array_count;
                }
            }
            break;
        case TG3_VALUE_OBJECT:
            if (v->object_count > 0 && v->object_data) {
                tg3_kv_pair *p = (tg3_kv_pair *)tg3__m_alloc(
                    c, (size_t)v->object_count * sizeof(tg3_kv_pair));
                if (p) {
                    for (i = 0; i < v->object_count; ++i) {
                        p[i].key = tg3__m_str(c, v->object_data[i].key);
                        p[i].value = tg3__m_value(c, &v->object_data[i].value);
                    }
                    o.object_data = p;
                    o.object_count = v->object_count;
                }
            }
            break;
        case TG3_VALUE_BINARY:
            if (v->binary_val.data && v->binary_val.count > 0) {
                uint8_t *b = (uint8_t *)tg3__m_alloc(c, (size_t)v->binary_val.count);
                if (b) {
                    TINYGLTF3_MEMCPY(b, v->binary_val.data, (size_t)v->binary_val.count);
                    o.binary_val.data = b;
                    o.binary_val.count = v->binary_val.count;
                }
            }
            break;
        default:
            break;
    }
    return o;
}

/* ---- clone (everything except buffer payloads) ------------------------ */

static void tg3__m_clone_model(tg3__mctx *c, const tg3_model *s, tg3_model *d,
                               uint32_t acc_cap, uint32_t bv_cap) {
    uint32_t i, j, k;

    d->asset.version = tg3__m_str(c, s->asset.version);
    d->asset.generator = tg3__m_str(c, s->asset.generator);
    d->asset.min_version = tg3__m_str(c, s->asset.min_version);
    d->asset.copyright = tg3__m_str(c, s->asset.copyright);
    d->asset.ext = tg3__m_ext(c, &s->asset.ext);
    d->default_scene = s->default_scene;
    d->thumbnails = tg3__m_i32(c, s->thumbnails, s->thumbnails_count);
    d->thumbnails_count = s->thumbnails ? s->thumbnails_count : 0;
    d->extensions_used = tg3__m_strs(c, s->extensions_used, s->extensions_used_count);
    d->extensions_used_count = s->extensions_used ? s->extensions_used_count : 0;
    d->extensions_required = tg3__m_strs(c, s->extensions_required, s->extensions_required_count);
    d->extensions_required_count = s->extensions_required ? s->extensions_required_count : 0;

    if (s->accessors_count > 0) {
        tg3_accessor *a = (tg3_accessor *)tg3__m_alloc(
            c, (size_t)acc_cap * sizeof(tg3_accessor));
        if (a) {
            TINYGLTF3_MEMSET(a, 0, (size_t)acc_cap * sizeof(tg3_accessor));
            for (i = 0; i < s->accessors_count; ++i) {
                const tg3_accessor *sa = &s->accessors[i];
                tg3_accessor *da = &a[i];
                *da = *sa;
                da->name = tg3__m_str(c, sa->name);
                da->min_values = tg3__m_f64(c, sa->min_values, sa->min_values_count);
                da->min_values_count = sa->min_values ? sa->min_values_count : 0;
                da->max_values = tg3__m_f64(c, sa->max_values, sa->max_values_count);
                da->max_values_count = sa->max_values ? sa->max_values_count : 0;
                da->sparse.indices.ext = tg3__m_ext(c, &sa->sparse.indices.ext);
                da->sparse.values.ext = tg3__m_ext(c, &sa->sparse.values.ext);
                da->sparse.ext = tg3__m_ext(c, &sa->sparse.ext);
                da->ext = tg3__m_ext(c, &sa->ext);
            }
            d->accessors = a;
            d->accessors_count = s->accessors_count;
        }
    }

    if (s->buffer_views_count > 0) {
        tg3_buffer_view *bv = (tg3_buffer_view *)tg3__m_alloc(
            c, (size_t)bv_cap * sizeof(tg3_buffer_view));
        if (bv) {
            TINYGLTF3_MEMSET(bv, 0, (size_t)bv_cap * sizeof(tg3_buffer_view));
            for (i = 0; i < s->buffer_views_count; ++i) {
                bv[i] = s->buffer_views[i];
                bv[i].name = tg3__m_str(c, s->buffer_views[i].name);
                bv[i].ext = tg3__m_ext(c, &s->buffer_views[i].ext);
            }
            d->buffer_views = bv;
            d->buffer_views_count = s->buffer_views_count;
        }
    }

    if (s->meshes_count > 0) {
        tg3_mesh *me = (tg3_mesh *)tg3__m_alloc(c, (size_t)s->meshes_count * sizeof(tg3_mesh));
        if (me) {
            TINYGLTF3_MEMSET(me, 0, (size_t)s->meshes_count * sizeof(tg3_mesh));
            for (i = 0; i < s->meshes_count; ++i) {
                const tg3_mesh *sm = &s->meshes[i];
                tg3_mesh *dm = &me[i];
                *dm = *sm;
                dm->name = tg3__m_str(c, sm->name);
                dm->weights = tg3__m_f64(c, sm->weights, sm->weights_count);
                dm->weights_count = sm->weights ? sm->weights_count : 0;
                if (sm->primitives_count > 0 && sm->primitives) {
                    tg3_primitive *pr = (tg3_primitive *)tg3__m_alloc(
                        c, (size_t)sm->primitives_count * sizeof(tg3_primitive));
                    if (pr) {
                        TINYGLTF3_MEMSET(pr, 0, (size_t)sm->primitives_count * sizeof(tg3_primitive));
                        for (j = 0; j < sm->primitives_count; ++j) {
                            const tg3_primitive *sp = &sm->primitives[j];
                            tg3_primitive *dp = &pr[j];
                            *dp = *sp;
                            if (sp->attributes_count > 0 && sp->attributes) {
                                tg3_str_int_pair *at = (tg3_str_int_pair *)tg3__m_alloc(
                                    c, (size_t)sp->attributes_count * sizeof(tg3_str_int_pair));
                                if (at) {
                                    for (k = 0; k < sp->attributes_count; ++k) {
                                        at[k].key = tg3__m_str(c, sp->attributes[k].key);
                                        at[k].value = sp->attributes[k].value;
                                    }
                                    dp->attributes = at;
                                } else {
                                    dp->attributes = NULL;
                                    dp->attributes_count = 0;
                                }
                            }
                            if (sp->targets_count > 0 && sp->targets) {
                                tg3_str_int_pair **ta = (tg3_str_int_pair **)tg3__m_alloc(
                                    c, (size_t)sp->targets_count * sizeof(tg3_str_int_pair *));
                                uint32_t *tc = (uint32_t *)tg3__m_alloc(
                                    c, (size_t)sp->targets_count * sizeof(uint32_t));
                                if (ta && tc) {
                                    for (k = 0; k < sp->targets_count; ++k) {
                                        uint32_t acount = sp->target_attribute_counts
                                            ? sp->target_attribute_counts[k] : 0;
                                        const tg3_str_int_pair *st = sp->targets[k];
                                        tg3_str_int_pair *dt = NULL;
                                        if (acount > 0 && st) {
                                            uint32_t ai;
                                            dt = (tg3_str_int_pair *)tg3__m_alloc(
                                                c, (size_t)acount * sizeof(tg3_str_int_pair));
                                            if (dt) {
                                                for (ai = 0; ai < acount; ++ai) {
                                                    dt[ai].key = tg3__m_str(c, st[ai].key);
                                                    dt[ai].value = st[ai].value;
                                                }
                                            } else {
                                                acount = 0;
                                            }
                                        }
                                        ta[k] = dt;
                                        tc[k] = acount;
                                    }
                                    dp->targets = (const tg3_str_int_pair *const *)ta;
                                    dp->target_attribute_counts = tc;
                                } else {
                                    dp->targets = NULL;
                                    dp->target_attribute_counts = NULL;
                                    dp->targets_count = 0;
                                }
                            }
                            dp->ext = tg3__m_ext(c, &sp->ext);
                        }
                        dm->primitives = pr;
                    }
                }
                dm->ext = tg3__m_ext(c, &sm->ext);
            }
            d->meshes = me;
            d->meshes_count = s->meshes_count;
        }
    }

    if (s->nodes_count > 0) {
        tg3_node *n = (tg3_node *)tg3__m_alloc(c, (size_t)s->nodes_count * sizeof(tg3_node));
        if (n) {
            TINYGLTF3_MEMSET(n, 0, (size_t)s->nodes_count * sizeof(tg3_node));
            for (i = 0; i < s->nodes_count; ++i) {
                const tg3_node *sn = &s->nodes[i];
                tg3_node *dn = &n[i];
                *dn = *sn;
                dn->name = tg3__m_str(c, sn->name);
                dn->lods = tg3__m_i32(c, sn->lods, sn->lods_count);
                dn->lods_count = sn->lods ? sn->lods_count : 0;
                dn->children = tg3__m_i32(c, sn->children, sn->children_count);
                dn->children_count = sn->children ? sn->children_count : 0;
                dn->weights = tg3__m_f64(c, sn->weights, sn->weights_count);
                dn->weights_count = sn->weights ? sn->weights_count : 0;
                dn->ext = tg3__m_ext(c, &sn->ext);
            }
            d->nodes = n;
            d->nodes_count = s->nodes_count;
        }
    }

    if (s->materials_count > 0) {
        tg3_material *mt = (tg3_material *)tg3__m_alloc(
            c, (size_t)s->materials_count * sizeof(tg3_material));
        if (mt) {
            TINYGLTF3_MEMSET(mt, 0, (size_t)s->materials_count * sizeof(tg3_material));
            for (i = 0; i < s->materials_count; ++i) {
                const tg3_material *sm = &s->materials[i];
                tg3_material *dm = &mt[i];
                *dm = *sm;
                dm->name = tg3__m_str(c, sm->name);
                dm->alpha_mode = tg3__m_str(c, sm->alpha_mode);
                dm->lods = tg3__m_i32(c, sm->lods, sm->lods_count);
                dm->lods_count = sm->lods ? sm->lods_count : 0;
                dm->pbr_metallic_roughness.base_color_texture.ext =
                    tg3__m_ext(c, &sm->pbr_metallic_roughness.base_color_texture.ext);
                dm->pbr_metallic_roughness.metallic_roughness_texture.ext =
                    tg3__m_ext(c, &sm->pbr_metallic_roughness.metallic_roughness_texture.ext);
                dm->pbr_metallic_roughness.ext = tg3__m_ext(c, &sm->pbr_metallic_roughness.ext);
                dm->normal_texture.ext = tg3__m_ext(c, &sm->normal_texture.ext);
                dm->occlusion_texture.ext = tg3__m_ext(c, &sm->occlusion_texture.ext);
                dm->emissive_texture.ext = tg3__m_ext(c, &sm->emissive_texture.ext);
                dm->ext = tg3__m_ext(c, &sm->ext);
            }
            d->materials = mt;
            d->materials_count = s->materials_count;
        }
    }

    if (s->textures_count > 0) {
        tg3_texture *tx = (tg3_texture *)tg3__m_alloc(
            c, (size_t)s->textures_count * sizeof(tg3_texture));
        if (tx) {
            for (i = 0; i < s->textures_count; ++i) {
                tx[i] = s->textures[i];
                tx[i].name = tg3__m_str(c, s->textures[i].name);
                tx[i].ext = tg3__m_ext(c, &s->textures[i].ext);
            }
            d->textures = tx;
            d->textures_count = s->textures_count;
        }
    }

    if (s->images_count > 0) {
        tg3_image *im = (tg3_image *)tg3__m_alloc(
            c, (size_t)s->images_count * sizeof(tg3_image));
        if (im) {
            for (i = 0; i < s->images_count; ++i) {
                const tg3_image *si = &s->images[i];
                tg3_image *di = &im[i];
                *di = *si;
                di->name = tg3__m_str(c, si->name);
                di->mime_type = tg3__m_str(c, si->mime_type);
                di->uri = tg3__m_str(c, si->uri);
                di->image.data = NULL;
                di->image.count = 0;
                if (si->image.data && si->image.count > 0) {
                    uint8_t *px = (uint8_t *)tg3__m_alloc(c, (size_t)si->image.count);
                    if (px) {
                        TINYGLTF3_MEMCPY(px, si->image.data, (size_t)si->image.count);
                        di->image.data = px;
                        di->image.count = si->image.count;
                    }
                }
                di->ext = tg3__m_ext(c, &si->ext);
            }
            d->images = im;
            d->images_count = s->images_count;
        }
    }

    if (s->skins_count > 0) {
        tg3_skin *sk = (tg3_skin *)tg3__m_alloc(c, (size_t)s->skins_count * sizeof(tg3_skin));
        if (sk) {
            for (i = 0; i < s->skins_count; ++i) {
                const tg3_skin *ss = &s->skins[i];
                tg3_skin *ds = &sk[i];
                *ds = *ss;
                ds->name = tg3__m_str(c, ss->name);
                ds->joints = tg3__m_i32(c, ss->joints, ss->joints_count);
                ds->joints_count = ss->joints ? ss->joints_count : 0;
                ds->ext = tg3__m_ext(c, &ss->ext);
            }
            d->skins = sk;
            d->skins_count = s->skins_count;
        }
    }

    if (s->samplers_count > 0) {
        tg3_sampler *sp = (tg3_sampler *)tg3__m_alloc(
            c, (size_t)s->samplers_count * sizeof(tg3_sampler));
        if (sp) {
            for (i = 0; i < s->samplers_count; ++i) {
                sp[i] = s->samplers[i];
                sp[i].name = tg3__m_str(c, s->samplers[i].name);
                sp[i].ext = tg3__m_ext(c, &s->samplers[i].ext);
            }
            d->samplers = sp;
            d->samplers_count = s->samplers_count;
        }
    }

    if (s->animations_count > 0) {
        tg3_animation *an = (tg3_animation *)tg3__m_alloc(
            c, (size_t)s->animations_count * sizeof(tg3_animation));
        if (an) {
            TINYGLTF3_MEMSET(an, 0, (size_t)s->animations_count * sizeof(tg3_animation));
            for (i = 0; i < s->animations_count; ++i) {
                const tg3_animation *sa = &s->animations[i];
                tg3_animation *da = &an[i];
                *da = *sa;
                da->name = tg3__m_str(c, sa->name);
                if (sa->channels_count > 0 && sa->channels) {
                    tg3_animation_channel *ch = (tg3_animation_channel *)tg3__m_alloc(
                        c, (size_t)sa->channels_count * sizeof(tg3_animation_channel));
                    if (ch) {
                        for (j = 0; j < sa->channels_count; ++j) {
                            ch[j] = sa->channels[j];
                            ch[j].target.path = tg3__m_str(c, sa->channels[j].target.path);
                            ch[j].target.ext = tg3__m_ext(c, &sa->channels[j].target.ext);
                            ch[j].ext = tg3__m_ext(c, &sa->channels[j].ext);
                        }
                        da->channels = ch;
                        da->channels_count = sa->channels_count;
                    }
                }
                if (sa->samplers_count > 0 && sa->samplers) {
                    tg3_animation_sampler *sm = (tg3_animation_sampler *)tg3__m_alloc(
                        c, (size_t)sa->samplers_count * sizeof(tg3_animation_sampler));
                    if (sm) {
                        for (j = 0; j < sa->samplers_count; ++j) {
                            sm[j] = sa->samplers[j];
                            sm[j].interpolation = tg3__m_str(c, sa->samplers[j].interpolation);
                            sm[j].ext = tg3__m_ext(c, &sa->samplers[j].ext);
                        }
                        da->samplers = sm;
                        da->samplers_count = sa->samplers_count;
                    }
                }
                da->ext = tg3__m_ext(c, &sa->ext);
            }
            d->animations = an;
            d->animations_count = s->animations_count;
        }
    }

    if (s->cameras_count > 0) {
        tg3_camera *cm = (tg3_camera *)tg3__m_alloc(
            c, (size_t)s->cameras_count * sizeof(tg3_camera));
        if (cm) {
            for (i = 0; i < s->cameras_count; ++i) {
                const tg3_camera *sc = &s->cameras[i];
                tg3_camera *dc = &cm[i];
                *dc = *sc;
                dc->name = tg3__m_str(c, sc->name);
                dc->type = tg3__m_str(c, sc->type);
                dc->perspective.ext = tg3__m_ext(c, &sc->perspective.ext);
                dc->orthographic.ext = tg3__m_ext(c, &sc->orthographic.ext);
                dc->ext = tg3__m_ext(c, &sc->ext);
            }
            d->cameras = cm;
            d->cameras_count = s->cameras_count;
        }
    }

    if (s->scenes_count > 0) {
        tg3_scene *sn = (tg3_scene *)tg3__m_alloc(
            c, (size_t)s->scenes_count * sizeof(tg3_scene));
        if (sn) {
            for (i = 0; i < s->scenes_count; ++i) {
                const tg3_scene *sc = &s->scenes[i];
                tg3_scene *ds = &sn[i];
                *ds = *sc;
                ds->name = tg3__m_str(c, sc->name);
                ds->nodes = tg3__m_i32(c, sc->nodes, sc->nodes_count);
                ds->nodes_count = sc->nodes ? sc->nodes_count : 0;
                ds->audio_emitters = tg3__m_i32(c, sc->audio_emitters, sc->audio_emitters_count);
                ds->audio_emitters_count = sc->audio_emitters ? sc->audio_emitters_count : 0;
                ds->ext = tg3__m_ext(c, &sc->ext);
            }
            d->scenes = sn;
            d->scenes_count = s->scenes_count;
        }
    }

    if (s->lights_count > 0) {
        tg3_light *li = (tg3_light *)tg3__m_alloc(
            c, (size_t)s->lights_count * sizeof(tg3_light));
        if (li) {
            for (i = 0; i < s->lights_count; ++i) {
                const tg3_light *sl = &s->lights[i];
                tg3_light *dl = &li[i];
                *dl = *sl;
                dl->name = tg3__m_str(c, sl->name);
                dl->type = tg3__m_str(c, sl->type);
                dl->spot.ext = tg3__m_ext(c, &sl->spot.ext);
                dl->ext = tg3__m_ext(c, &sl->ext);
            }
            d->lights = li;
            d->lights_count = s->lights_count;
        }
    }

    if (s->audio_sources_count > 0) {
        tg3_audio_source *asrc = (tg3_audio_source *)tg3__m_alloc(
            c, (size_t)s->audio_sources_count * sizeof(tg3_audio_source));
        if (asrc) {
            for (i = 0; i < s->audio_sources_count; ++i) {
                const tg3_audio_source *ss = &s->audio_sources[i];
                tg3_audio_source *ds = &asrc[i];
                *ds = *ss;
                ds->name = tg3__m_str(c, ss->name);
                ds->uri = tg3__m_str(c, ss->uri);
                ds->mime_type = tg3__m_str(c, ss->mime_type);
                ds->ext = tg3__m_ext(c, &ss->ext);
            }
            d->audio_sources = asrc;
            d->audio_sources_count = s->audio_sources_count;
        }
    }

    if (s->audio_emitters_count > 0) {
        tg3_audio_emitter *aem = (tg3_audio_emitter *)tg3__m_alloc(
            c, (size_t)s->audio_emitters_count * sizeof(tg3_audio_emitter));
        if (aem) {
            for (i = 0; i < s->audio_emitters_count; ++i) {
                const tg3_audio_emitter *se = &s->audio_emitters[i];
                tg3_audio_emitter *de = &aem[i];
                *de = *se;
                de->name = tg3__m_str(c, se->name);
                de->type = tg3__m_str(c, se->type);
                de->distance_model = tg3__m_str(c, se->distance_model);
                de->positional.ext = tg3__m_ext(c, &se->positional.ext);
                de->ext = tg3__m_ext(c, &se->ext);
            }
            d->audio_emitters = aem;
            d->audio_emitters_count = s->audio_emitters_count;
        }
    }

    if (s->files_count > 0) {
        tg3_file *fi = (tg3_file *)tg3__m_alloc(
            c, (size_t)s->files_count * sizeof(tg3_file));
        if (fi) {
            for (i = 0; i < s->files_count; ++i) {
                const tg3_file *sf = &s->files[i];
                tg3_file *df = &fi[i];
                *df = *sf;
                df->uri = tg3__m_str(c, sf->uri);
                df->mime_type = tg3__m_str(c, sf->mime_type);
                df->ext = tg3__m_ext(c, &sf->ext);
            }
            d->files = fi;
            d->files_count = s->files_count;
        }
    }

    d->ext = tg3__m_ext(c, &s->ext);
}

/* ---- small query helpers ---------------------------------------------- */

static int32_t tg3__m_find_attr(const tg3_str_int_pair *attrs, uint32_t n,
                                const char *name) {
    uint32_t i;
    if (!attrs) return -1;
    for (i = 0; i < n; ++i) {
        if (tg3__str_eq_cstr(&attrs[i].key, name)) return attrs[i].value;
    }
    return -1;
}

static int tg3__m_is_anim_output(const tg3_model *m, int32_t a) {
    uint32_t i, j;
    for (i = 0; i < m->animations_count; ++i) {
        const tg3_animation *an = &m->animations[i];
        for (j = 0; j < an->samplers_count; ++j)
            if (an->samplers[j].output == a) return 1;
    }
    return 0;
}

static int tg3__m_static_kind(const tg3_str *key) {
    if (tg3__str_eq_cstr(key, "POSITION")) return TG3__MIR_K_VEC3;
    if (tg3__str_eq_cstr(key, "NORMAL")) return TG3__MIR_K_VEC3;
    if (tg3__str_eq_cstr(key, "TANGENT")) return TG3__MIR_K_TANG;
    return TG3__MIR_K_IDENTITY;
}

static int tg3__m_anim_kind(const tg3_str *path) {
    if (tg3__str_eq_cstr(path, "translation")) return TG3__MIR_K_VEC3;
    if (tg3__str_eq_cstr(path, "rotation")) return TG3__MIR_K_QUAT;
    return TG3__MIR_K_IDENTITY;
}

/* ---- element read ----------------------------------------------------- */

static int tg3__m_read_comp(const tg3_accessor *acc, const uint8_t *base,
                            uint64_t off, uint32_t comp, double *out) {
    int32_t cs = tg3_component_size(acc->component_type);
    uint64_t at = off + (uint64_t)comp * (uint64_t)cs;
    (void)base;
    switch (acc->component_type) {
        case TG3_COMPONENT_TYPE_FLOAT: { float v; TINYGLTF3_MEMCPY(&v, base + at, 4); *out = (double)v; return 1; }
        case TG3_COMPONENT_TYPE_BYTE: { int8_t v; TINYGLTF3_MEMCPY(&v, base + at, 1); *out = (double)v; return 1; }
        case TG3_COMPONENT_TYPE_UNSIGNED_BYTE: { uint8_t v; TINYGLTF3_MEMCPY(&v, base + at, 1); *out = (double)v; return 1; }
        case TG3_COMPONENT_TYPE_SHORT: { int16_t v; TINYGLTF3_MEMCPY(&v, base + at, 2); *out = (double)v; return 1; }
        case TG3_COMPONENT_TYPE_UNSIGNED_SHORT: { uint16_t v; TINYGLTF3_MEMCPY(&v, base + at, 2); *out = (double)v; return 1; }
        case TG3_COMPONENT_TYPE_UNSIGNED_INT: { uint32_t v; TINYGLTF3_MEMCPY(&v, base + at, 4); *out = (double)v; return 1; }
        default: return 0;
    }
}

/* Decode element `elem` of `acc`, base data plus sparse overrides, into `vals`
 * (nc values). Returns 0 on unreadable data. */
static int tg3__m_element(const tg3_model *m, const tg3_accessor *acc,
                          uint64_t elem, double *vals, uint32_t nc) {
    uint32_t c;
    if (acc->buffer_view >= 0) {
        const tg3_buffer_view *bv;
        const uint8_t *base;
        uint32_t elem_size = (uint32_t)(nc * (uint32_t)tg3_component_size(acc->component_type));
        uint64_t stride, off;
        if ((uint32_t)acc->buffer_view >= m->buffer_views_count) return 0;
        bv = &m->buffer_views[acc->buffer_view];
        if (bv->buffer < 0 || (uint32_t)bv->buffer >= m->buffers_count) return 0;
        base = m->buffers[bv->buffer].data.data;
        if (!base) return 0;
        stride = bv->byte_stride ? (uint64_t)bv->byte_stride : elem_size;
        off = bv->byte_offset + acc->byte_offset + elem * stride;
        if (off > m->buffers[bv->buffer].data.count ||
            elem_size > m->buffers[bv->buffer].data.count - off) return 0;
        for (c = 0; c < nc; ++c) {
            if (!tg3__m_read_comp(acc, base, off, c, &vals[c])) return 0;
        }
    } else {
        for (c = 0; c < nc; ++c) vals[c] = 0.0;
    }
    if (acc->sparse.is_sparse && acc->sparse.count > 0) {
        const tg3_accessor_sparse *sp = &acc->sparse;
        const tg3_buffer_view *ibv, *vsv;
        const uint8_t *idata, *vdata;
        int32_t ics;
        uint32_t k;
        if (sp->indices.buffer_view < 0 || sp->values.buffer_view < 0) return 1;
        if ((uint32_t)sp->indices.buffer_view >= m->buffer_views_count ||
            (uint32_t)sp->values.buffer_view >= m->buffer_views_count) return 0;
        ibv = &m->buffer_views[sp->indices.buffer_view];
        vsv = &m->buffer_views[sp->values.buffer_view];
        if (ibv->buffer < 0 || (uint32_t)ibv->buffer >= m->buffers_count ||
            vsv->buffer < 0 || (uint32_t)vsv->buffer >= m->buffers_count) return 0;
        idata = m->buffers[ibv->buffer].data.data;
        vdata = m->buffers[vsv->buffer].data.data;
        ics = tg3_component_size(sp->indices.component_type);
        if (!idata || !vdata || ics <= 0) return 0;
        for (k = 0; k < (uint32_t)sp->count; ++k) {
            uint64_t idx = 0;
            uint64_t ioff = ibv->byte_offset + sp->indices.byte_offset + (uint64_t)k * (uint64_t)ics;
            if (ioff > m->buffers[ibv->buffer].data.count ||
                (uint64_t)ics > m->buffers[ibv->buffer].data.count - ioff) return 0;
            switch (sp->indices.component_type) {
                case TG3_COMPONENT_TYPE_UNSIGNED_BYTE: { uint8_t v; TINYGLTF3_MEMCPY(&v, idata + ioff, 1); idx = v; break; }
                case TG3_COMPONENT_TYPE_UNSIGNED_SHORT: { uint16_t v; TINYGLTF3_MEMCPY(&v, idata + ioff, 2); idx = v; break; }
                case TG3_COMPONENT_TYPE_UNSIGNED_INT: { uint32_t v; TINYGLTF3_MEMCPY(&v, idata + ioff, 4); idx = v; break; }
                default: return 0;
            }
            if (idx != elem) continue;
            {
                uint32_t es = (uint32_t)(nc * (uint32_t)tg3_component_size(acc->component_type));
                uint64_t voff2 = vsv->byte_offset + sp->values.byte_offset + (uint64_t)k * es;
                if (voff2 > m->buffers[vsv->buffer].data.count ||
                    es > m->buffers[vsv->buffer].data.count - voff2) return 0;
                for (c = 0; c < nc; ++c) {
                    if (!tg3__m_read_comp(acc, vdata, voff2, c, &vals[c])) return 0;
                }
            }
            break;
        }
    }
    return 1;
}

/* Apply the mirror linear map to one element in place. */
static void tg3__m_reflect(double *v, uint32_t nc, int kind) {
    uint32_t c, r;
    switch (kind) {
        case TG3__MIR_K_VEC3:
            if (nc >= 1) v[0] = -v[0];
            break;
        case TG3__MIR_K_TANG:
            if (nc >= 1) v[0] = -v[0];
            if (nc >= 4) v[3] = -v[3];
            break;
        case TG3__MIR_K_QUAT:
            /* Conjugation by diag(-1,1,1) maps the rotation axis n to
             * (n.x, -n.y, -n.z) and keeps the angle: q'=(x,-y,-z,w). */
            if (nc >= 2) v[1] = -v[1];
            if (nc >= 3) v[2] = -v[2];
            break;
        case TG3__MIR_K_MAT4:
            if (nc == 16u) {
                for (c = 0; c < 4; ++c) {
                    for (r = 0; r < 4; ++r) {
                        double x = v[c * 4 + r];
                        if (r == 0) x = -x;
                        if (c == 0) x = -x;
                        v[c * 4 + r] = x;
                    }
                }
            }
            break;
        default:
            break;
    }
}

/* ---- accessor derivation (planning + cache) --------------------------- */

#define TG3__MIR_KINDS 6

/* Number of references that may each need a derived accessor (upper bound). */
static uint32_t tg3__m_ref_bound(const tg3_model *s) {
    uint64_t n = 0;
    uint32_t i, j, k;
    for (i = 0; i < s->meshes_count; ++i) {
        const tg3_mesh *me = &s->meshes[i];
        for (j = 0; j < me->primitives_count; ++j) {
            const tg3_primitive *p = &me->primitives[j];
            n += (uint64_t)p->attributes_count + 1u;
            for (k = 0; k < p->targets_count; ++k)
                n += p->target_attribute_counts ? p->target_attribute_counts[k] : 0;
        }
    }
    n += (uint64_t)s->skins_count;
    /* Each animation sampler may need an identity copy of its input and a
     * mapped/copied output: two derived accessors per sampler. */
    for (i = 0; i < s->animations_count; ++i)
        n += (uint64_t)s->animations[i].samplers_count * 2u;
    return (uint32_t)(n + 8u);
}

static uint32_t tg3__m_elem_bytes(const tg3_accessor *a, int kind) {
    int32_t nc = tg3_num_components(a->type);
    int32_t cs = tg3_component_size(a->component_type);
    if (nc <= 0 || cs <= 0) return 0;
    if (kind == TG3__MIR_K_IDENTITY || kind == TG3__MIR_K_INDEX) {
        return (uint32_t)(nc * cs);
    }
    return (uint32_t)(nc * 4);
}

/* Register a derived accessor keyed by (accessor, kind, pairing). Returns its
 * destination accessor index (>= src_count) or -1 on error. On first
 * registration the entry is appended and its size accounted. */
static int32_t tg3__m_derive(tg3__mir_wctx *w, int32_t src_idx, int kind, int pairing,
                             const char *path) {
    const tg3_accessor *sa;
    int32_t slot;
    int32_t dst_idx;
    uint32_t elem_bytes;
    tg3__m_entry *e;

    if (src_idx < 0 || (uint32_t)src_idx >= w->src->accessors_count) {
        tg3__m_failf(&w->m, TG3_ERR_MIRROR_INVALID_MODEL, path,
                     "accessor index %d out of range", src_idx);
        return -1;
    }
    sa = &w->src->accessors[src_idx];
    elem_bytes = tg3__m_elem_bytes(sa, kind);
    if (elem_bytes == 0u) {
        tg3__m_failf(&w->m, TG3_ERR_MIRROR_INVALID_MODEL, path,
                     "accessor %d has an invalid type/componentType", src_idx);
        return -1;
    }
    slot = (((int32_t)src_idx * TG3__MIR_KINDS) + kind) * 2 + (pairing ? 1 : 0);
    if (w->cache[slot] >= 0) return w->cache[slot];
    if (w->entries_count >= w->entries_cap) {
        tg3__m_failf(&w->m, TG3_ERR_MIRROR_INVALID_MODEL, path, "too many derived accessors");
        return -1;
    }
    dst_idx = (int32_t)w->entries_count;
    e = &w->entries[w->entries_count++];
    e->src_acc = src_idx;
    e->kind = kind;
    e->flags = pairing ? 1 : 0;
    e->dst_acc = dst_idx;
    e->count = sa->count;
    e->elem_bytes = elem_bytes;
    e->offset = (w->bytes_used + 3u) & ~(uint64_t)3u;
    w->bytes_used = e->offset + e->count * elem_bytes;
    if (w->bytes_used > w->bytes_cap) {
        tg3__m_failf(&w->m, TG3_ERR_MIRROR_INVALID_MODEL, path, "mirror buffer overflow");
        return -1;
    }
    w->cache[slot] = dst_idx;
    return dst_idx;
}

/* Kind used by animation sampler `sampler` (via its channels' paths). */
static int tg3__m_sampler_kind(const tg3_model *s, uint32_t anim_idx, uint32_t sampler_idx,
                               int *ok) {
    const tg3_animation *an = &s->animations[anim_idx];
    int kind = -1;
    uint32_t i;
    *ok = 1;
    for (i = 0; i < an->channels_count; ++i) {
        int k;
        if (an->channels[i].sampler != (int32_t)sampler_idx) continue;
        k = tg3__m_anim_kind(&an->channels[i].target.path);
        if (kind < 0) kind = k;
        else if (kind != k) {
            *ok = 0;
            return TG3__MIR_K_IDENTITY;
        }
    }
    return kind < 0 ? TG3__MIR_K_IDENTITY : kind;
}

/* Walk every place a derived accessor may be needed. In PLAN mode this only
 * fills the cache/entry table. Rewrite mode assigns destination indices to the
 * references. */
static void tg3__m_walk(tg3__mir_wctx *w, int rewrite) {
    const tg3_model *s = w->src;
    tg3_model *d = w->dst;
    uint32_t i, j, k;

    for (i = 0; i < s->meshes_count && !w->m.failed; ++i) {
        tg3_mesh *dm = (tg3_mesh *)&d->meshes[i];
        for (j = 0; j < s->meshes[i].primitives_count; ++j) {
            const tg3_primitive *p = &s->meshes[i].primitives[j];
            tg3_primitive *dp = (tg3_primitive *)&dm->primitives[j];
            int indexed = p->indices >= 0;
            int pairing = indexed ? 0 : 1;
            uint32_t a;
            for (a = 0; a < p->attributes_count; ++a) {
                int kind = tg3__m_static_kind(&p->attributes[a].key);
                int32_t dst_acc;
                /* Every attribute is rebuilt into the fresh buffer; only the
                 * winding pairing differs (indices carry it for indexed
                 * primitives, vertex order for non-indexed ones). */
                dst_acc = tg3__m_derive(w, p->attributes[a].value, kind, pairing,
                                        "/meshes/primitives/attributes");
                if (dst_acc < 0) return;
                if (rewrite) ((tg3_str_int_pair *)dp->attributes)[a].value = dst_acc;
            }
            if (indexed) {
                int32_t dst_acc = tg3__m_derive(w, p->indices, TG3__MIR_K_INDEX, 1,
                                                "/meshes/primitives/indices");
                if (dst_acc < 0) return;
                if (rewrite) dp->indices = dst_acc;
            }
            for (k = 0; k < p->targets_count && !w->m.failed; ++k) {
                uint32_t acount = p->target_attribute_counts ? p->target_attribute_counts[k] : 0;
                const tg3_str_int_pair *ta = p->targets ? p->targets[k] : NULL;
                for (a = 0; a < acount; ++a) {
                    int kind = tg3__m_static_kind(&ta[a].key);
                    int32_t dst_acc;
                    dst_acc = tg3__m_derive(w, ta[a].value, kind, pairing,
                                            "/meshes/primitives/targets");
                    if (dst_acc < 0) return;
                    if (rewrite) ((tg3_str_int_pair *)dp->targets[k])[a].value = dst_acc;
                }
            }
        }
    }
    if (w->m.failed) return;

    for (i = 0; i < s->skins_count; ++i) {
        int32_t ibm = s->skins[i].inverse_bind_matrices;
        int32_t dst_acc;
        if (ibm < 0) continue;
        dst_acc = tg3__m_derive(w, ibm, TG3__MIR_K_MAT4, 0, "/skins/inverseBindMatrices");
        if (dst_acc < 0) return;
        if (rewrite) ((tg3_skin *)&d->skins[i])->inverse_bind_matrices = dst_acc;
    }
    if (w->m.failed) return;

    for (i = 0; i < s->animations_count; ++i) {
        const tg3_animation *an = &s->animations[i];
        tg3_animation *da = (tg3_animation *)&d->animations[i];
        for (j = 0; j < an->samplers_count; ++j) {
            int ok;
            int kind = tg3__m_sampler_kind(s, i, j, &ok);
            int32_t dst_acc;
            if (!ok) {
                tg3__m_failf(&w->m, TG3_ERR_MIRROR_UNSUPPORTED, "/animations",
                             "animations[%u].samplers[%u] is shared by channels with "
                             "different target paths", i, j);
                return;
            }
            if (kind == TG3__MIR_K_IDENTITY) {
                /* Scale/weights outputs are copied verbatim; the input accessor
                 * is always copied verbatim too. */
                dst_acc = tg3__m_derive(w, an->samplers[j].output, TG3__MIR_K_IDENTITY, 0,
                                        "/animations/samplers/output");
                if (dst_acc < 0) return;
                if (rewrite) ((tg3_animation_sampler *)da->samplers)[j].output = dst_acc;
            } else {
                dst_acc = tg3__m_derive(w, an->samplers[j].output, kind, 0,
                                        "/animations/samplers/output");
                if (dst_acc < 0) return;
                if (rewrite) ((tg3_animation_sampler *)da->samplers)[j].output = dst_acc;
            }
            dst_acc = tg3__m_derive(w, an->samplers[j].input, TG3__MIR_K_IDENTITY, 0,
                                    "/animations/samplers/input");
            if (dst_acc < 0) return;
            if (rewrite) ((tg3_animation_sampler *)da->samplers)[j].input = dst_acc;
        }
    }
}

/* ---- emitting derived accessors --------------------------------------- */

static int tg3__m_store_as(int32_t ct, double v, uint8_t *dst) {
    switch (ct) {
        case TG3_COMPONENT_TYPE_FLOAT: { float f = (float)v; TINYGLTF3_MEMCPY(dst, &f, 4); return 1; }
        case TG3_COMPONENT_TYPE_BYTE: { int8_t b = (int8_t)v; TINYGLTF3_MEMCPY(dst, &b, 1); return 1; }
        case TG3_COMPONENT_TYPE_UNSIGNED_BYTE: { uint8_t b = (uint8_t)v; TINYGLTF3_MEMCPY(dst, &b, 1); return 1; }
        case TG3_COMPONENT_TYPE_SHORT: { int16_t s = (int16_t)v; TINYGLTF3_MEMCPY(dst, &s, 2); return 1; }
        case TG3_COMPONENT_TYPE_UNSIGNED_SHORT: { uint16_t s = (uint16_t)v; TINYGLTF3_MEMCPY(dst, &s, 2); return 1; }
        case TG3_COMPONENT_TYPE_UNSIGNED_INT: { uint32_t u = (uint32_t)v; TINYGLTF3_MEMCPY(dst, &u, 4); return 1; }
        case TG3_COMPONENT_TYPE_INT: { int32_t s = (int32_t)v; TINYGLTF3_MEMCPY(dst, &s, 4); return 1; }
        default: return 0;
    }
}

/* Emit one derived accessor's metadata + bytes. */
static int tg3__m_emit_entry(tg3__mir_wctx *w, const tg3__m_entry *e) {
    const tg3_model *m = w->src;
    const tg3_accessor *sa = &m->accessors[e->src_acc];
    uint32_t nc = (uint32_t)tg3_num_components(sa->type);
    uint32_t cs = (uint32_t)tg3_component_size(sa->component_type);
    uint32_t out_cs = (e->kind == TG3__MIR_K_IDENTITY || e->kind == TG3__MIR_K_INDEX)
                          ? cs : 4u;
    tg3_accessor *da = (tg3_accessor *)&w->dst->accessors[e->dst_acc];
    tg3_buffer_view *bv;
    uint8_t *base;
    double *vals;
    uint64_t j;
    uint32_t c;

    if (nc == 0u || nc > 16u || cs == 0u) {
        tg3__m_failf(&w->m, TG3_ERR_MIRROR_INVALID_MODEL, "/accessors",
                     "accessor %d has an unsupported layout", e->src_acc);
        return 0;
    }
    vals = (double *)TINYGLTF3_MALLOC((size_t)nc * sizeof(double));
    if (!vals) {
        tg3__m_failf(&w->m, TG3_ERR_OUT_OF_MEMORY, "/accessors", "out of memory");
        return 0;
    }

    *da = *sa;
    da->name = tg3__m_str(&w->m, sa->name);
    da->buffer_view = (int32_t)w->new_bv;
    da->byte_offset = 0;
    da->count = e->count;
    da->type = sa->type;
    da->component_type = (e->kind == TG3__MIR_K_IDENTITY || e->kind == TG3__MIR_K_INDEX)
                             ? sa->component_type : TG3_COMPONENT_TYPE_FLOAT;
    da->normalized = (e->kind == TG3__MIR_K_IDENTITY) ? sa->normalized : 0;
    da->sparse.is_sparse = 0;
    da->sparse.count = 0;
    da->sparse.indices.buffer_view = -1;
    da->sparse.values.buffer_view = -1;
    da->min_values = NULL;
    da->max_values = NULL;
    da->min_values_count = 0;
    da->max_values_count = 0;
    da->ext = tg3__m_ext(&w->m, &sa->ext);

    bv = (tg3_buffer_view *)&w->dst->buffer_views[w->new_bv];
    TINYGLTF3_MEMSET(bv, 0, sizeof(*bv));
    bv->buffer = 0;
    bv->byte_offset = e->offset;
    bv->byte_length = e->count * (uint64_t)e->elem_bytes;
    bv->byte_stride = 0;
    bv->target = 0;

    base = w->buf ? w->buf + bv->byte_offset : NULL;
    if (e->count > 0 && !base) { TINYGLTF3_FREE(vals); return 0; }
    for (j = 0; j < e->count; ++j) {
        uint64_t src_elem = j;
        if (e->flags) {
            /* Winding reversal: swap the 2nd/3rd element of each triangle. */
            switch (j % 3u) {
                case 1u: src_elem = j + 1u; break;
                case 2u: src_elem = j - 1u; break;
                default: break;
            }
            if (src_elem >= e->count) src_elem = j;
        }
        if (!tg3__m_element(m, sa, src_elem, vals, nc)) {
            TINYGLTF3_FREE(vals);
            tg3__m_failf(&w->m, TG3_ERR_MIRROR_INVALID_MODEL, "/accessors",
                         "accessors[%d] element %llu is unreadable", e->src_acc,
                         (unsigned long long)src_elem);
            return 0;
        }
        if (e->kind != TG3__MIR_K_IDENTITY && e->kind != TG3__MIR_K_INDEX) {
            tg3__m_reflect(vals, nc, e->kind);
        }
        for (c = 0; c < nc; ++c) {
            uint8_t *at = base + (size_t)j * e->elem_bytes + (size_t)c * out_cs;
            if (!tg3__m_store_as(da->component_type, vals[c], at)) {
                TINYGLTF3_FREE(vals);
                tg3__m_failf(&w->m, TG3_ERR_MIRROR_INVALID_MODEL, "/accessors",
                             "cannot encode accessor %d component type %d",
                             e->src_acc, da->component_type);
                return 0;
            }
        }
    }
    TINYGLTF3_FREE(vals);
    w->new_bv++;
    return 1;
}


/* ---- preflight -------------------------------------------------------- */

/* Reject what cannot be faithfully mirrored, before any conversion. Only
 * structural checks here; data readability is caught during emission. */
static void tg3__m_preflight(tg3__mir_wctx *w) {
    const tg3_model *s = w->src;
    uint32_t i, j, k;

    if (s->extensions_required_count > 0 || s->extensions_used_count > 0) {
        for (i = 0; i < s->extensions_required_count; ++i) {
            const tg3_str *e = &s->extensions_required[i];
            if (tg3__str_eq_cstr(e, "KHR_draco_mesh_compression") ||
                tg3__str_eq_cstr(e, "EXT_meshopt_compression") ||
                tg3__str_eq_cstr(e, "KHR_mesh_quantization")) {
                tg3__m_failf(&w->m, TG3_ERR_MIRROR_UNSUPPORTED, "/extensionsRequired",
                             "extension '%.*s' rewrites or quantizes geometry; cannot mirror",
                             (int)e->len, e->data);
                return;
            }
        }
        for (i = 0; i < s->extensions_used_count; ++i) {
            const tg3_str *e = &s->extensions_used[i];
            if (tg3__str_eq_cstr(e, "KHR_draco_mesh_compression") ||
                tg3__str_eq_cstr(e, "EXT_meshopt_compression")) {
                tg3__m_failf(&w->m, TG3_ERR_MIRROR_UNSUPPORTED, "/extensionsUsed",
                             "compressed geometry extension '%.*s' present; cannot mirror",
                             (int)e->len, e->data);
                return;
            }
        }
    }

    for (i = 0; i < s->meshes_count && !w->m.failed; ++i) {
        const tg3_mesh *me = &s->meshes[i];
        for (j = 0; j < me->primitives_count; ++j) {
            const tg3_primitive *p = &me->primitives[j];
            uint32_t x;
            for (x = 0; x < p->ext.extensions_count; ++x) {
                const tg3_str *n = &p->ext.extensions[x].name;
                if (tg3__str_eq_cstr(n, "KHR_draco_mesh_compression") ||
                    tg3__str_eq_cstr(n, "EXT_meshopt_compression") ||
                    tg3__str_eq_cstr(n, "KHR_materials_variants")) {
                    tg3__m_failf(&w->m, TG3_ERR_MIRROR_UNSUPPORTED, "/meshes",
                                 "meshes[%u].primitives[%u] uses extension '%.*s'; cannot mirror",
                                 i, j, (int)n->len, n->data);
                    return;
                }
            }
            if (p->mode != -1 && p->mode != TG3_MODE_TRIANGLES) {
                tg3__m_failf(&w->m, TG3_ERR_MIRROR_UNSUPPORTED, "/meshes",
                             "meshes[%u].primitives[%u] mode %d; only TRIANGLES mirrors winding",
                             i, j, p->mode);
                return;
            }
            {
                int32_t pa = tg3__m_find_attr(p->attributes, p->attributes_count, "POSITION");
                int32_t na = tg3__m_find_attr(p->attributes, p->attributes_count, "NORMAL");
                int32_t ta = tg3__m_find_attr(p->attributes, p->attributes_count, "TANGENT");
                int32_t aids[3];
                aids[0] = pa; aids[1] = na; aids[2] = ta;
                /* A mesh attribute accessor shared with an animation output
                 * would be rewritten for geometry but kept live for the
                 * animation; reject every such sharing. */
                for (k = 0; k < p->attributes_count; ++k) {
                    int32_t a = p->attributes[k].value;
                    if (a >= 0 && (uint32_t)a < s->accessors_count && tg3__m_is_anim_output(s, a)) {
                        tg3__m_failf(&w->m, TG3_ERR_MIRROR_UNSUPPORTED, "/meshes",
                                     "meshes[%u].primitives[%u] attribute '%.*s' (accessor %d) "
                                     "is shared with an animation output", i, j,
                                     (int)p->attributes[k].key.len, p->attributes[k].key.data, a);
                        return;
                    }
                }
                for (k = 0; k < 3u; ++k) {
                    int32_t a = aids[k];
                    const char *nm = k == 0u ? "POSITION" : (k == 1u ? "NORMAL" : "TANGENT");
                    if (a < 0) continue;
                    if ((uint32_t)a >= s->accessors_count) {
                        tg3__m_failf(&w->m, TG3_ERR_MIRROR_INVALID_MODEL, "/meshes",
                                     "meshes[%u].primitives[%u] %s accessor %d out of range",
                                     i, j, nm, a);
                        return;
                    }
                    if (s->accessors[a].component_type != TG3_COMPONENT_TYPE_FLOAT) {
                        tg3__m_failf(&w->m, TG3_ERR_MIRROR_UNSUPPORTED, "/meshes",
                                     "meshes[%u].primitives[%u] %s is not FLOAT", i, j, nm);
                        return;
                    }
                    if (k < 2u && s->accessors[a].type != TG3_TYPE_VEC3) {
                        tg3__m_failf(&w->m, TG3_ERR_MIRROR_UNSUPPORTED, "/meshes",
                                     "meshes[%u].primitives[%u] %s is not VEC3", i, j, nm);
                        return;
                    }
                    if (k == 2u && (s->accessors[a].type != TG3_TYPE_VEC4 &&
                                    s->accessors[a].type != TG3_TYPE_VEC3)) {
                        tg3__m_failf(&w->m, TG3_ERR_MIRROR_UNSUPPORTED, "/meshes",
                                     "meshes[%u].primitives[%u] TANGENT is neither VEC4 nor VEC3", i, j);
                        return;
                    }
                    if (s->accessors[a].buffer_view < 0) {
                        tg3__m_failf(&w->m, TG3_ERR_MIRROR_INVALID_MODEL, "/meshes",
                                     "meshes[%u].primitives[%u] %s has no base buffer data", i, j, nm);
                        return;
                    }
                    if (tg3__m_is_anim_output(s, a)) {
                        tg3__m_failf(&w->m, TG3_ERR_MIRROR_UNSUPPORTED, "/meshes",
                                     "meshes[%u].primitives[%u] %s shares animation output accessor %d",
                                     i, j, nm, a);
                        return;
                    }
                }
            }
            if (p->indices >= 0) {
                int32_t a = p->indices;
                if ((uint32_t)a >= s->accessors_count ||
                    s->accessors[a].buffer_view < 0 ||
                    s->accessors[a].type != TG3_TYPE_SCALAR) {
                    tg3__m_failf(&w->m, TG3_ERR_MIRROR_INVALID_MODEL, "/meshes",
                                 "meshes[%u].primitives[%u] indices accessor %d out of range, "
                                 "not SCALAR, or unloaded", i, j, a);
                    return;
                }
                if (p->mode == TG3_MODE_TRIANGLES && s->accessors[a].count % 3u != 0u) {
                    tg3__m_failf(&w->m, TG3_ERR_MIRROR_INVALID_MODEL, "/meshes",
                                 "meshes[%u].primitives[%u] index count %llu is not a multiple of 3",
                                 i, j, (unsigned long long)s->accessors[a].count);
                    return;
                }
                if (tg3__m_is_anim_output(s, a)) {
                    tg3__m_failf(&w->m, TG3_ERR_MIRROR_UNSUPPORTED, "/meshes",
                                 "meshes[%u].primitives[%u] index accessor %d shared with animation", i, j, a);
                    return;
                }
            }
            if (p->indices < 0 && p->mode == TG3_MODE_TRIANGLES) {
                int32_t pa = tg3__m_find_attr(p->attributes, p->attributes_count, "POSITION");
                if (pa >= 0 && (uint32_t)pa < s->accessors_count &&
                    s->accessors[pa].count % 3u != 0u) {
                    tg3__m_failf(&w->m, TG3_ERR_MIRROR_INVALID_MODEL, "/meshes",
                                 "meshes[%u].primitives[%u] POSITION count %llu is not a multiple of 3",
                                 i, j, (unsigned long long)s->accessors[pa].count);
                    return;
                }
            }
            for (k = 0; k < p->targets_count; ++k) {
                uint32_t acount = p->target_attribute_counts ? p->target_attribute_counts[k] : 0;
                const tg3_str_int_pair *ta = p->targets ? p->targets[k] : NULL;
                uint32_t ai;
                for (ai = 0; ai < acount; ++ai) {
                    int32_t a = ta[ai].value;
                    int kind = tg3__m_static_kind(&ta[ai].key);
                    if ((uint32_t)a >= s->accessors_count ||
                        s->accessors[a].component_type != TG3_COMPONENT_TYPE_FLOAT ||
                        s->accessors[a].buffer_view < 0) {
                        tg3__m_failf(&w->m, TG3_ERR_MIRROR_UNSUPPORTED, "/meshes",
                                     "meshes[%u].primitives[%u].targets[%u] '%.*s' accessor %d is not "
                                     "a loaded FLOAT accessor", i, j, k,
                                     (int)ta[ai].key.len, ta[ai].key.data, a);
                        return;
                    }
                    if (tg3__m_is_anim_output(s, a)) {
                        tg3__m_failf(&w->m, TG3_ERR_MIRROR_UNSUPPORTED, "/meshes",
                                     "morph target accessor %d shared with animation output", a);
                        return;
                    }
                    if (kind != TG3__MIR_K_IDENTITY) {
                        if (s->accessors[a].type != TG3_TYPE_VEC3) {
                            tg3__m_failf(&w->m, TG3_ERR_MIRROR_UNSUPPORTED, "/meshes",
                                         "morph target '%.*s' is not VEC3",
                                         (int)ta[ai].key.len, ta[ai].key.data);
                            return;
                        }
                    }
                }
            }
        }
    }
    if (w->m.failed) return;

    for (i = 0; i < s->skins_count; ++i) {
        int32_t ibm = s->skins[i].inverse_bind_matrices;
        if (ibm < 0) continue;
        if ((uint32_t)ibm >= s->accessors_count ||
            s->accessors[ibm].component_type != TG3_COMPONENT_TYPE_FLOAT ||
            s->accessors[ibm].type != TG3_TYPE_MAT4 ||
            s->accessors[ibm].buffer_view < 0) {
            tg3__m_failf(&w->m, TG3_ERR_MIRROR_UNSUPPORTED, "/skins",
                         "skins[%u].inverseBindMatrices must be a loaded FLOAT MAT4", i);
            return;
        }
        if (tg3__m_is_anim_output(s, ibm)) {
            tg3__m_failf(&w->m, TG3_ERR_MIRROR_UNSUPPORTED, "/skins",
                         "skins[%u].inverseBindMatrices accessor %d shared with animation", i, ibm);
            return;
        }
    }
    if (w->m.failed) return;

    for (i = 0; i < s->animations_count; ++i) {
        const tg3_animation *an = &s->animations[i];
        for (j = 0; j < an->channels_count; ++j) {
            const tg3_str *path = &an->channels[j].target.path;
            if (!(tg3__str_eq_cstr(path, "translation") || tg3__str_eq_cstr(path, "rotation") ||
                  tg3__str_eq_cstr(path, "scale") || tg3__str_eq_cstr(path, "weights"))) {
                tg3__m_failf(&w->m, TG3_ERR_MIRROR_UNSUPPORTED, "/animations",
                             "animations[%u].channels[%u].target.path '%.*s' unsupported",
                             i, j, (int)path->len, path->data);
                return;
            }
            if ((uint32_t)an->channels[j].sampler >= an->samplers_count) {
                tg3__m_failf(&w->m, TG3_ERR_MIRROR_INVALID_MODEL, "/animations",
                             "animations[%u].channels[%u].sampler out of range", i, j);
                return;
            }
        }
        for (j = 0; j < an->samplers_count; ++j) {
            int32_t in = an->samplers[j].input;
            int32_t out = an->samplers[j].output;
            const tg3_str *ip = &an->samplers[j].interpolation;
            if ((uint32_t)in >= s->accessors_count || (uint32_t)out >= s->accessors_count ||
                s->accessors[in].component_type != TG3_COMPONENT_TYPE_FLOAT ||
                s->accessors[in].buffer_view < 0 || s->accessors[out].buffer_view < 0) {
                tg3__m_failf(&w->m, TG3_ERR_MIRROR_UNSUPPORTED, "/animations",
                             "animations[%u].samplers[%u] input/output are not loaded FLOAT accessors",
                             i, j);
                return;
            }
            if (ip->len != 0 && !tg3__str_eq_cstr(ip, "LINEAR") &&
                !tg3__str_eq_cstr(ip, "STEP") && !tg3__str_eq_cstr(ip, "CUBICSPLINE")) {
                tg3__m_failf(&w->m, TG3_ERR_MIRROR_UNSUPPORTED, "/animations",
                             "animations[%u].samplers[%u] interpolation '%.*s' unsupported",
                             i, j, (int)ip->len, ip->data);
                return;
            }
        }
    }
}

/* ---- public entry ------------------------------------------------------ */

static void tg3__m_transform_nodes(const tg3_model *s, tg3_model *d) {
    uint32_t i;
    for (i = 0; i < s->nodes_count; ++i) {
        const tg3_node *sn = &s->nodes[i];
        tg3_node *dn = (tg3_node *)&d->nodes[i];
        if (sn->has_matrix) {
            uint32_t c, r;
            for (c = 0; c < 4; ++c) {
                for (r = 0; r < 4; ++r) {
                    double v = sn->matrix[c * 4 + r];
                    if (r == 0) v = -v;
                    if (c == 0) v = -v;
                    dn->matrix[c * 4 + r] = v;
                }
            }
            dn->has_matrix = 1;
        } else {
            /* Local R * L * R with R = diag(-1,1,1): rotation keeps x and w,
             * negates y/z; translation negates x; scale is unchanged. */
            dn->rotation[0] = sn->rotation[0];
            dn->rotation[1] = -sn->rotation[1];
            dn->rotation[2] = -sn->rotation[2];
            dn->rotation[3] = sn->rotation[3];
            dn->translation[0] = -sn->translation[0];
            dn->translation[1] = sn->translation[1];
            dn->translation[2] = sn->translation[2];
            dn->scale[0] = sn->scale[0];
            dn->scale[1] = sn->scale[1];
            dn->scale[2] = sn->scale[2];
            dn->has_matrix = 0;
        }
    }
}

TINYGLTF3_API tg3_error_code tg3_mirror_model_x(
    tg3_model *dst, tg3_error_stack *errors,
    const tg3_model *src, const tg3_mirror_options *options) {
    tg3__mir_wctx w;
    tg3_parse_options po;
    uint64_t i;
    tg3_error_code ret;
    uint32_t cache_len;

    if (!dst) return TG3_ERR_INVALID_VALUE;
    tg3__model_init(dst);
    if (!src) return TG3_ERR_INVALID_VALUE;
    if (dst == src) {
        tg3__error_push(errors, TG3_SEVERITY_ERROR, TG3_ERR_INVALID_VALUE,
                        "destination and source model must be distinct", NULL, -1);
        return TG3_ERR_INVALID_VALUE;
    }

    TINYGLTF3_MEMSET(&w, 0, sizeof(w));
    w.m.errors = errors;
    w.m.code = TG3_OK;
    w.src = src;

    /* Create the destination arena. */
    tg3_parse_options_init(&po);
    if (options) po.memory = options->memory;
    w.m.arena = tg3__arena_create(&po.memory);
    if (!w.m.arena) {
        tg3__error_push(errors, TG3_SEVERITY_ERROR, TG3_ERR_OUT_OF_MEMORY,
                        "Failed to create mirror arena", NULL, -1);
        return TG3_ERR_OUT_OF_MEMORY;
    }

    /* Preflight on the source; then size and clone the destination. */
    w.dst = dst;
    /* Temporarily point dst->arena_ so error strings land in the new arena. */
    dst->arena_ = w.m.arena;

    /* Refuse models with no loaded buffers: geometry cannot be mirrored. */
    if (src->buffers_count == 0) {
        tg3__m_failf(&w.m, TG3_ERR_MIRROR_UNSUPPORTED, "/buffers",
                     "model has no buffers; vertex/animation data must be loaded to mirror");
        goto fail;
    }
    for (i = 0; i < src->buffers_count; ++i) {
        if (src->buffers[i].data.count == 0 && src->buffers[i].byte_length > 0) {
            tg3__m_failf(&w.m, TG3_ERR_MIRROR_INVALID_MODEL, "/buffers",
                         "buffers[%llu] data is not loaded", (unsigned long long)i);
            goto fail;
        }
    }

    /* A source accessor may be referenced both as an animation output and as
     * mesh geometry / skin IBM; the mirror keeps the animation stream and
     * rebuilds geometry, so the shared accessor would diverge. Reject. */
    tg3__m_preflight(&w);
    if (w.m.failed) goto fail;

    cache_len = src->accessors_count * TG3__MIR_KINDS * 2u;
    if (cache_len == 0) cache_len = 2u;
    w.cache = (int32_t *)tg3__m_alloc(&w.m, (size_t)cache_len * sizeof(int32_t));
    if (!w.cache) goto fail;
    for (i = 0; i < cache_len; ++i) w.cache[i] = -1;

    w.entries_cap = tg3__m_ref_bound(src);
    w.entries = (tg3__m_entry *)tg3__m_alloc(&w.m, (size_t)w.entries_cap * sizeof(tg3__m_entry));
    w.acc_cap = src->accessors_count + w.entries_cap + 8u;
    w.bv_cap = src->buffer_views_count + w.entries_cap + 8u +
               src->images_count + src->audio_sources_count;
    if (!w.entries) goto fail;

    /* Bytes are assigned as derived entries are registered (4-byte aligned,
     * tightly packed, FLOAT output except verbatim copies). Give a generous
     * capacity so a bug in sizing cannot overflow the flat buffer. */
    w.bytes_cap = 0;
    {
        uint64_t est = 0;
        uint32_t a;
        for (a = 0; a < src->accessors_count; ++a) {
            uint32_t nc = (uint32_t)tg3_num_components(src->accessors[a].type);
            if (nc > 16u) nc = 16u;
            est += src->accessors[a].count * (uint64_t)nc * 4u;
        }
        w.bytes_cap = (src->accessors_count + 1u) * est + 64u;
    }

    tg3__m_clone_model(&w.m, src, dst, w.acc_cap, w.bv_cap);
    if (w.m.failed) goto fail;
    dst->accessors_count = src->accessors_count;
    /* The flat destination buffer has its own bufferViews; the source's are
     * dropped. Every retained source accessor is marked data-less below. */
    dst->buffer_views_count = 0;

    /* Plan then rewrite all accessor references. */
    w.new_acc = 0;
    w.new_bv = 0;
    w.bytes_used = 0;
    tg3__m_walk(&w, 0);
    if (w.m.failed) goto fail;
    tg3__m_walk(&w, 1);
    if (w.m.failed) goto fail;

    /* Every reference now names a derived accessor (compact 0-based indices);
     * source accessors are not emitted. */

    /* Node transforms (R * L * R). */
    tg3__m_transform_nodes(src, dst);

    /* Copy non-accessor bufferViews (image / audio payloads) into the flat
     * buffer so the output model is self-contained. */
    {
        uint32_t nraw = 0, ii;
        for (ii = 0; ii < src->images_count; ++ii) if (src->images[ii].buffer_view >= 0) nraw++;
        for (ii = 0; ii < src->audio_sources_count; ++ii) if (src->audio_sources[ii].buffer_view >= 0) nraw++;
        if (nraw > 0) {
            w.raws = (tg3__m_rawview *)tg3__m_alloc(&w.m, (size_t)nraw * sizeof(tg3__m_rawview));
            if (!w.raws) goto fail;
            w.raws_cap = nraw;
            for (ii = 0; ii < src->images_count; ++ii) {
                int32_t sb = src->images[ii].buffer_view;
                if (sb < 0) continue;
                if ((uint32_t)sb >= src->buffer_views_count ||
                    src->buffer_views[sb].buffer < 0 ||
                    (uint32_t)src->buffer_views[sb].buffer >= src->buffers_count) {
                    tg3__m_failf(&w.m, TG3_ERR_MIRROR_INVALID_MODEL, "/images",
                                 "images[%u].bufferView %d is not a loaded buffer view", ii, sb);
                    goto fail;
                }
                w.raws[w.raws_count].kind = 0;
                w.raws[w.raws_count].src_idx = (int32_t)ii;
                w.raws[w.raws_count].src_bv = sb;
                w.raws[w.raws_count].offset = (w.bytes_used + 3u) & ~(uint64_t)3u;
                w.raws[w.raws_count].size = src->buffer_views[sb].byte_length;
                w.bytes_used = w.raws[w.raws_count].offset + w.raws[w.raws_count].size;
                w.raws_count++;
            }
            for (ii = 0; ii < src->audio_sources_count; ++ii) {
                int32_t sb = src->audio_sources[ii].buffer_view;
                if (sb < 0) continue;
                if ((uint32_t)sb >= src->buffer_views_count ||
                    src->buffer_views[sb].buffer < 0 ||
                    (uint32_t)src->buffer_views[sb].buffer >= src->buffers_count) {
                    tg3__m_failf(&w.m, TG3_ERR_MIRROR_INVALID_MODEL, "/audioSources",
                                 "audio_sources[%u].bufferView %d is not a loaded buffer view", ii, sb);
                    goto fail;
                }
                w.raws[w.raws_count].kind = 1;
                w.raws[w.raws_count].src_idx = (int32_t)ii;
                w.raws[w.raws_count].src_bv = sb;
                w.raws[w.raws_count].offset = (w.bytes_used + 3u) & ~(uint64_t)3u;
                w.raws[w.raws_count].size = src->buffer_views[sb].byte_length;
                w.bytes_used = w.raws[w.raws_count].offset + w.raws[w.raws_count].size;
                w.raws_count++;
            }
        }
    }

    /* Allocate the flat destination buffer and emit accessor data. */
    {
        uint64_t buf_len = (w.bytes_used + 3u) & ~(uint64_t)3u;
        uint8_t *buf = (uint8_t *)tg3__m_alloc(&w.m, (size_t)(buf_len ? buf_len : 1u));
        tg3_buffer *b;
        if (!buf) goto fail;
        TINYGLTF3_MEMSET(buf, 0, (size_t)(buf_len ? buf_len : 1u));
        w.buf = buf;

        /* Accessors/BufferViews: original slots are dropped, derived entries
         * appended. Keep destination counts aligned with the allocation caps. */
        dst->accessors_count = w.entries_count;
        dst->buffer_views_count = w.entries_count + w.raws_count;
        for (i = 0; i < w.entries_count; ++i) {
            if (!tg3__m_emit_entry(&w, &w.entries[i])) goto fail;
        }
        for (i = 0; i < w.raws_count; ++i) {
            tg3_buffer_view *bv = (tg3_buffer_view *)&dst->buffer_views[w.new_bv];
            const tg3_buffer_view *sb = &src->buffer_views[w.raws[i].src_bv];
            const uint8_t *sbase = src->buffers[sb->buffer].data.data;
            TINYGLTF3_MEMSET(bv, 0, sizeof(*bv));
            bv->buffer = 0;
            bv->byte_offset = w.raws[i].offset;
            bv->byte_length = w.raws[i].size;
            bv->byte_stride = 0;
            bv->target = 0;
            if (w.raws[i].size > 0) {
                if (!sbase || sb->byte_offset > src->buffers[sb->buffer].data.count ||
                    w.raws[i].size > src->buffers[sb->buffer].data.count - sb->byte_offset) {
                    tg3__m_failf(&w.m, TG3_ERR_MIRROR_INVALID_MODEL, "/",
                                 "raw bufferView payload is truncated");
                    goto fail;
                }
                TINYGLTF3_MEMCPY(buf + w.raws[i].offset, sbase + sb->byte_offset,
                                 (size_t)w.raws[i].size);
            }
            if (w.raws[i].kind == 0) {
                ((tg3_image *)&dst->images[w.raws[i].src_idx])->buffer_view = (int32_t)w.new_bv;
            } else {
                ((tg3_audio_source *)&dst->audio_sources[w.raws[i].src_idx])->buffer_view = (int32_t)w.new_bv;
            }
            w.new_bv++;
        }

        /* One buffer holding all copied and derived bytes. */
        b = (tg3_buffer *)tg3__m_alloc(&w.m, sizeof(tg3_buffer));
        if (!b) goto fail;
        TINYGLTF3_MEMSET(b, 0, sizeof(*b));
        b->byte_length = buf_len;
        b->data.data = buf;
        b->data.count = buf_len;
        b->name = tg3__m_str(&w.m, src->asset.generator);
        dst->buffers = b;
        dst->buffers_count = 1;
    }

    ret = w.m.failed ? w.m.code : TG3_OK;
    return ret;

fail:
    if (w.m.code == TG3_OK) w.m.code = TG3_ERR_MIRROR_INVALID_MODEL;
    /* Keep the arena alive: error messages live in it and remain valid until
     * the caller frees the (now empty) destination model. */
    {
        tg3_arena *ar = w.m.arena;
        TINYGLTF3_MEMSET(dst, 0, sizeof(*dst));
        dst->arena_ = ar;
        dst->default_scene = -1;
    }
    return w.m.code;
}
