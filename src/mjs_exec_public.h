/*
 * Copyright (c) 2016 Cesanta Software Limited
 * All rights reserved
 */

#ifndef MJS_EXEC_PUBLIC_H_
#define MJS_EXEC_PUBLIC_H_

#include "mjs_core_public.h"
#include <stdio.h>

#if defined(__cplusplus)
extern "C" {
#endif /* __cplusplus */

mjs_err_t mjs_exec(struct mjs *, const char *src, mjs_val_t *res);
mjs_err_t mjs_exec_buf(struct mjs *, const char *src, size_t, mjs_val_t *res);

mjs_err_t mjs_exec_file(struct mjs *mjs, const char *path, mjs_val_t *res);

/*
 * Validates a serialized bcode part (the output of the mJS compiler) without
 * a VM, without executing it and without modifying it. On success returns
 * MJS_OK and, when `bad_offset` is non-NULL, sets it to SIZE_MAX. On failure
 * returns MJS_BAD_ARGS_ERROR (or MJS_OUT_OF_MEMORY if the verifier itself
 * cannot allocate) and sets `bad_offset` to the byte offset relative to the
 * start of the part at which the problem was diagnosed.
 *
 * This only proves structural integrity and interpreter stack discipline:
 * every operand is fully present and in range, all control-flow edges land on
 * real instruction boundaries, and data/argument/scope/loop states stay
 * consistent. It is NOT a sandbox: it does not isolate FFI calls, memory
 * mapping APIs or any other host side effects reachable from the code.
 */
mjs_err_t mjs_validate_bcode(const void *data, size_t len,
                             size_t *bad_offset);

/*
 * Validates `data` as a bcode part, then makes a private, NUL-terminated copy
 * and loads it into `mjs` as a new owned bcode part executed by the regular
 * interpreter. The caller may free or overwrite `data` as soon as this call
 * returns; functions loaded this way remain usable from later scripts.
 *
 * On validation failure nothing is loaded: the number of parts, bcode_len,
 * the global object and every interpreter stack keep their previous contents
 * and lengths, and `*res` (when non-NULL) is set to undefined. On success the
 * usual mjs_exec runtime error conventions apply to dynamic errors raised by
 * the program itself. Like mjs_validate_bcode(), this is not an FFI/host-side
 * effect sandbox.
 */
mjs_err_t mjs_exec_bcode(struct mjs *mjs, const void *data, size_t len,
                         mjs_val_t *res);
mjs_err_t mjs_apply(struct mjs *mjs, mjs_val_t *res, mjs_val_t func,
                    mjs_val_t this_val, int nargs, mjs_val_t *args);
mjs_err_t mjs_call(struct mjs *mjs, mjs_val_t *res, mjs_val_t func,
                   mjs_val_t this_val, int nargs, ...);
mjs_val_t mjs_get_this(struct mjs *mjs);

#if defined(__cplusplus)
}
#endif /* __cplusplus */

#endif /* MJS_EXEC_PUBLIC_H_ */
