/*
 * Copyright (c) 2016 Cesanta Software Limited
 * All rights reserved
 */

#ifndef MJS_FFI_PUBLIC_H_
#define MJS_FFI_PUBLIC_H_

#include "mjs_core_public.h"

#if defined(__cplusplus)
extern "C" {
#endif /* __cplusplus */

enum mjs_ffi_ctype {
  MJS_FFI_CTYPE_NONE,
  MJS_FFI_CTYPE_USERDATA,
  MJS_FFI_CTYPE_CALLBACK,
  MJS_FFI_CTYPE_INT,
  MJS_FFI_CTYPE_BOOL,
  MJS_FFI_CTYPE_DOUBLE,
  MJS_FFI_CTYPE_FLOAT,
  MJS_FFI_CTYPE_CHAR_PTR,
  MJS_FFI_CTYPE_VOID_PTR,
  MJS_FFI_CTYPE_STRUCT_MG_STR_PTR,
  MJS_FFI_CTYPE_STRUCT_MG_STR,
  MJS_FFI_CTYPE_INVALID,
};

typedef void *(mjs_ffi_resolver_t)(void *handle, const char *symbol);

void mjs_set_ffi_resolver(struct mjs *mjs, mjs_ffi_resolver_t *dlsym);

/*
 * FFI binding domains.
 *
 * A binding domain is a capability scope.  `ffi()` captures the domain which
 * was selected when it bound successfully, so that later selection changes do
 * not move existing bindings to another scope.  Revoking a domain permanently
 * disables every binding and callback that belongs to it, while leaving other
 * domains (including the default legacy domain) untouched.
 *
 * Handles are owned by the VM that created them and remain valid until that
 * VM is destroyed.  All functions must be called from the owner VM's thread.
 * These calls return their status directly and do not modify the VM's pending
 * JS error.
 */
struct mjs_ffi_domain;

/* Create a new active (not revoked) domain owned by `mjs`. */
struct mjs_ffi_domain *mjs_ffi_domain_create(struct mjs *mjs);

/*
 * Select the domain used by future top-level `ffi()` bindings.  NULL selects
 * the default, unrevocable legacy domain.  Selecting a revoked domain fails.
 */
mjs_err_t mjs_ffi_domain_select(struct mjs *mjs,
                                struct mjs_ffi_domain *domain);

/*
 * Permanently revoke `domain`.  NULL (the default domain) cannot be revoked.
 * Revocation is idempotent.
 */
mjs_err_t mjs_ffi_domain_revoke(struct mjs *mjs,
                                struct mjs_ffi_domain *domain);

#if defined(__cplusplus)
}
#endif /* __cplusplus */

#endif /* MJS_FFI_PUBLIC_H_ */
