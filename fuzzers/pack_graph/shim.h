/*
 * C shim declarations used by the pack_graph harness.  Kept free of any
 * libgit2-internal header so that C++ translation units can include it.
 */
#ifndef INCLUDE_pack_graph_shim_h__
#define INCLUDE_pack_graph_shim_h__

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Idempotent libgit2 runtime initialization.  The harness core calls this
 * before it hashes or compresses anything; it is safe to call repeatedly. */
int pg_runtime_init(void);

/* SHA-1 over `len` bytes, using libgit2's bundled SHA-1. */
int pg_sha1(const unsigned char *data, size_t len, unsigned char out[20]);

/* zlib-deflate using libgit2's bundled zlib.  `*out` is malloc(3)'d. */
int pg_deflate(const unsigned char *data, size_t len,
		unsigned char **out, size_t *out_len);

#ifdef __cplusplus
}
#endif

#endif
