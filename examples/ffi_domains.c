/*
 * Two FFI binding domains in one mJS VM.
 *
 * The native side only keeps ordinary counters and the callback pointers it
 * was handed.  Domain A is granted a binding and a callback, then revoked;
 * domain B keeps both working.  Run it with the modular library:
 *
 *   make -s -f task_support/build.mk .task-build/libmjs.a
 *   cc -std=c99 -I. -Isrc -Isrc/frozen examples/ffi_domains.c \
 *      .task-build/libmjs.a -lm -o .task-build/ffi_domains
 *   .task-build/ffi_domains
 */

#include "mjs.h"

#include <stdio.h>
#include <string.h>

static int native_calls = 0;
static int saved_cb_invocations = 0;
static int (*saved_cb_a)(int, void *) = NULL;
static void *saved_ud_a = NULL;
static int (*saved_cb_b)(int, void *) = NULL;
static void *saved_ud_b = NULL;

static int native_add(int a, int b) {
  native_calls++;
  return a + b;
}

/* The two domains hand native code the same JS function; native keeps each
 * pointer in its own slot so neither overwrites the other. */
static void native_save_a(int (*cb)(int, void *), void *ud) {
  saved_cb_a = cb;
  saved_ud_a = ud;
}

static void native_save_b(int (*cb)(int, void *), void *ud) {
  saved_cb_b = cb;
  saved_ud_b = ud;
}

static void *resolver(void *handle, const char *symbol) {
  (void) handle;
  if (strcmp(symbol, "native_add") == 0) return (void *) native_add;
  if (strcmp(symbol, "native_save_a") == 0) return (void *) native_save_a;
  if (strcmp(symbol, "native_save_b") == 0) return (void *) native_save_b;
  return NULL;
}

static mjs_val_t get(struct mjs *mjs, const char *name) {
  return mjs_get(mjs, mjs_get_global(mjs), name, strlen(name));
}

int main(void) {
  struct mjs *mjs;
  struct mjs_ffi_domain *domain_a, *domain_b;
  mjs_val_t res = mjs_mk_undefined();
  mjs_val_t fa, fb;

  mjs = mjs_create();
  if (mjs == NULL) return 1;
  mjs_set_ffi_resolver(mjs, resolver);

  domain_a = mjs_ffi_domain_create(mjs);
  domain_b = mjs_ffi_domain_create(mjs);
  if (domain_a == NULL || domain_b == NULL) return 1;

  /* Domain A: one direct binding and one callback registered with native. */
  if (mjs_ffi_domain_select(mjs, domain_a) != MJS_OK) return 1;
  if (mjs_exec(mjs,
               "let hits = 0;"
               "function cb(x,u){ hits = hits + 1; return x + u; }"
               "let fa = ffi('int native_add(int,int)');"
               "let ra = ffi('void native_save_a(int(*)(int,userdata),userdata)');"
               "ra(cb, 5)",
               &res) != MJS_OK) {
    mjs_print_error(mjs, stderr, "domain A setup", 1);
    return 1;
  }
  fa = get(mjs, "fa");
  mjs_own(mjs, &fa);

  /* Domain B: same shape, different capabilities. */
  if (mjs_ffi_domain_select(mjs, domain_b) != MJS_OK) return 1;
  if (mjs_exec(mjs,
               "let fb = ffi('int native_add(int,int)');"
               "let rb = ffi('void native_save_b(int(*)(int,userdata),userdata)');"
               "rb(cb, 7)",
               &res) != MJS_OK) {
    mjs_print_error(mjs, stderr, "domain B setup", 1);
    return 1;
  }
  fb = get(mjs, "fb");
  mjs_own(mjs, &fb);

  if (mjs_exec(mjs, "fa(2,3)", &res) != MJS_OK) return 1;
  saved_cb_invocations++;
  printf("before revoke: A=%d callback_A=%d native_calls=%d\n",
         mjs_get_int(mjs, res), saved_cb_a(10, saved_ud_a), native_calls);

  /* Revoke A.  Its cached binding and its saved callback go dead; B and the
   * default domain are untouched. */
  if (mjs_ffi_domain_revoke(mjs, domain_a) != MJS_OK) return 1;

  if (mjs_exec(mjs, "fb(2,3)", &res) != MJS_OK) return 1;
  printf("A callback after revoke: %d (expect 0, no JS entry)\n",
         saved_cb_a(10, saved_ud_a));
  saved_cb_invocations++;
  printf("after revoke:  B=%d callback_B=%d native_calls=%d\n",
         mjs_get_int(mjs, res), saved_cb_b(10, saved_ud_b), native_calls);

  /* The host can still reach A's old binding directly; it is refused. */
  {
    mjs_val_t args[2];
    mjs_err_t err;
    args[0] = mjs_mk_number(mjs, 4);
    args[1] = mjs_mk_number(mjs, 5);
    err = mjs_apply(mjs, &res, fa, mjs_mk_undefined(), 2, args);
    printf("C mjs_apply on A: %s\n", mjs_strerror(mjs, err));
  }

  /* Default domain keeps its legacy behaviour. */
  mjs_set_errorf(mjs, MJS_OK, NULL);
  if (mjs_ffi_domain_select(mjs, NULL) != MJS_OK) return 1;
  if (mjs_exec(mjs, "let fd = ffi('int native_add(int,int)'); fd(4,5)",
               &res) != MJS_OK) {
    mjs_print_error(mjs, stderr, "default domain", 1);
    return 1;
  }
  printf("default after revoke: %d native_calls=%d saved_cb_invocations=%d\n",
         mjs_get_int(mjs, res), native_calls, saved_cb_invocations);

  mjs_disown(mjs, &fa);
  mjs_disown(mjs, &fb);
  mjs_destroy(mjs);
  saved_cb_a = NULL;
  saved_ud_a = NULL;
  saved_cb_b = NULL;
  saved_ud_b = NULL;
  return 0;
}
