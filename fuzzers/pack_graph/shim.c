/*
 * C shim for the pack_graph harness.
 *
 * libgit2's internal headers (hash.h, zstream.h, ...) are not wrapped in
 * `extern "C"`, so a C++ translation unit cannot include them and link
 * against the library's C symbols portably.  This small C translation unit
 * includes those headers and exposes plain C entry points that the C++ code
 * can call.  It uses the SHA-1 and zlib implementations that ship with
 * libgit2's source tree (sha1dc and deps/zlib); no system git or system
 * crypto is involved.
 */

#include <stdlib.h>
#include <string.h>

#include "git2.h"
#include "hash.h"
#include "zstream.h"

#include "shim.h"

int pg_runtime_init(void)
{
	static int initialized = 0;
	if (!initialized) {
		if (git_libgit2_init() < 0)
			return -1;
		initialized = 1;
	}
	return 0;
}

int pg_sha1(const unsigned char *data, size_t len, unsigned char out[20])
{
	return git_hash_buf(out, data, len, GIT_HASH_ALGORITHM_SHA1);
}

int pg_deflate(const unsigned char *data, size_t len,
		unsigned char **out, size_t *out_len)
{
	git_str buf = GIT_STR_INIT;
	int error;

	*out = NULL;
	*out_len = 0;

	if (pg_runtime_init() < 0)
		return -1;

	if ((error = git_zstream_deflatebuf(&buf, data, len)) < 0) {
		git_str_dispose(&buf);
		return -1;
	}

	*out = malloc(buf.size ? buf.size : 1);
	if (*out == NULL) {
		git_str_dispose(&buf);
		return -1;
	}

	memcpy(*out, buf.ptr, buf.size);
	*out_len = buf.size;
	git_str_dispose(&buf);

	return 0;
}
