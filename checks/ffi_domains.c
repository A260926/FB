/*
 * Target checks for the FFI domain capability API.
 *
 * The native side is deliberately tiny: ordinary counters plus saved callback
 * pointers, no files, processes or network.
 */

#include "../task_support/check.h"

#include "mjs.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct harness {
  struct mjs *mjs;
  int resolver_enabled;
  int add_calls;
  int b_calls;
  int hits;
  int resolve_calls;
  struct mjs_ffi_domain *revoke_target;
  void *saved[4];
  void *ud[4];
};

static struct harness H;

static void harness_reset(struct mjs *mjs) {
  memset(&H, 0, sizeof(H));
  H.mjs = mjs;
  H.resolver_enabled = 1;
}

/* --- native fixtures ---------------------------------------------------- */

static int nat_add(int a, int b) {
  H.add_calls++;
  return a + b;
}

static int nat_b(int x) {
  H.b_calls++;
  return x + 1;
}

static int nat_revoke_self(int x) {
  (void) x;
  if (H.revoke_target != NULL) {
    TASK_CHECK(mjs_ffi_domain_revoke(H.mjs, H.revoke_target) == MJS_OK);
  }
  return 0;
}

static void nat_save(void *fn, void *ud, int slot) {
  H.saved[slot] = fn;
  H.ud[slot] = ud;
}

static void nat_save0(void *fn, void *ud) {
  nat_save(fn, ud, 0);
}
static void nat_save1(void *fn, void *ud) {
  nat_save(fn, ud, 1);
}
static void nat_save2(void *fn, void *ud) {
  nat_save(fn, ud, 2);
}
static void nat_save3(void *fn, void *ud) {
  nat_save(fn, ud, 3);
}

static int nat_call0(int x) {
  int (*cb)(int, void *) = (int (*)(int, void *)) H.saved[0];
  return cb != NULL ? cb(x, H.ud[0]) : -1;
}
static int nat_call1(int x) {
  int (*cb)(int, void *) = (int (*)(int, void *)) H.saved[1];
  return cb != NULL ? cb(x, H.ud[1]) : -1;
}
static int nat_call2(int x) {
  int (*cb)(int, void *) = (int (*)(int, void *)) H.saved[2];
  return cb != NULL ? cb(x, H.ud[2]) : -1;
}

static void *resolver(void *handle, const char *name) {
  (void) handle;
  H.resolve_calls++;
  if (!H.resolver_enabled) return NULL;
  if (strcmp(name, "d_add") == 0) return (void *) nat_add;
  if (strcmp(name, "d_b") == 0) return (void *) nat_b;
  if (strcmp(name, "d_revoke_self") == 0) return (void *) nat_revoke_self;
  if (strcmp(name, "d_save0") == 0) return (void *) nat_save0;
  if (strcmp(name, "d_save1") == 0) return (void *) nat_save1;
  if (strcmp(name, "d_save2") == 0) return (void *) nat_save2;
  if (strcmp(name, "d_save3") == 0) return (void *) nat_save3;
  if (strcmp(name, "d_call0") == 0) return (void *) nat_call0;
  if (strcmp(name, "d_call1") == 0) return (void *) nat_call1;
  if (strcmp(name, "d_call2") == 0) return (void *) nat_call2;
  return NULL;
}

/* --- helpers ------------------------------------------------------------ */

/* `MJS_UNDEFINED` relies on tags that are not exposed by the public
 * amalgamated header, so use the documented constructor instead. */
#define U mjs_mk_undefined()

static struct mjs *new_vm(void) {
  struct mjs *mjs = mjs_create();
  if (mjs != NULL) mjs_set_ffi_resolver(mjs, resolver);
  return mjs;
}

static mjs_err_t run(const char *src) {
  mjs_val_t r = U;
  return mjs_exec(H.mjs, src, &r);
}

static mjs_val_t global(const char *name) {
  return mjs_get(H.mjs, mjs_get_global(H.mjs), name, strlen(name));
}

static mjs_val_t global_owned(const char *name) {
  mjs_val_t v = global(name);
  mjs_own(H.mjs, &v);
  return v;
}

static mjs_err_t apply2(mjs_val_t fn, int a, int b, mjs_val_t *res) {
  mjs_val_t args[2];
  args[0] = mjs_mk_number(H.mjs, a);
  args[1] = mjs_mk_number(H.mjs, b);
  return mjs_apply(H.mjs, res, fn, U, 2, args);
}

static int msg_has(const char *needle) {
  const char *msg = mjs_strerror(H.mjs, MJS_TYPE_ERROR);
  return msg != NULL && strstr(msg, needle) != NULL;
}

static void clear_error(void) {
  mjs_set_errorf(H.mjs, MJS_OK, NULL);
}

/* --- binding group ------------------------------------------------------ */

static int case_binding_select_revoke(void) {
  struct mjs *mjs = new_vm();
  struct mjs_ffi_domain *a, *b;
  mjs_val_t fa = U, fb = U, res = U;

  TASK_CHECK(mjs != NULL);
  harness_reset(mjs);
  a = mjs_ffi_domain_create(mjs);
  b = mjs_ffi_domain_create(mjs);
  TASK_CHECK(a != NULL && b != NULL);

  TASK_CHECK(mjs_ffi_domain_select(mjs, a) == MJS_OK);
  TASK_CHECK(run("let fa = ffi('int d_add(int,int)')") == MJS_OK);
  fa = global_owned("fa");

  TASK_CHECK(mjs_ffi_domain_select(mjs, b) == MJS_OK);
  TASK_CHECK(run("let fb = ffi('int d_add(int,int)')") == MJS_OK);
  fb = global_owned("fb");

  /* Old binding keeps its captured domain after a selection change. */
  TASK_CHECK(apply2(fa, 2, 3, &res) == MJS_OK);
  TASK_CHECK(mjs_get_int(mjs, res) == 5 && H.add_calls == 1);

  TASK_CHECK(mjs_ffi_domain_revoke(mjs, a) == MJS_OK);

  /* Direct script call is refused before native code runs. */
  TASK_CHECK(run("fa(1,2)") == MJS_TYPE_ERROR);
  TASK_CHECK(msg_has("FFI domain revoked"));
  TASK_CHECK(H.add_calls == 1);
  TASK_CHECK(run("let ok = 1 + 1") == MJS_OK);

  /* Function.apply is refused as well. */
  TASK_CHECK(run("fa.apply(null,[3,4])") == MJS_TYPE_ERROR);
  TASK_CHECK(msg_has("FFI domain revoked"));
  TASK_CHECK(H.add_calls == 1);
  TASK_CHECK(run("let ok2 = 2 + 2") == MJS_OK);

  /* Public C mjs_apply is refused too. */
  TASK_CHECK(apply2(fa, 5, 6, &res) == MJS_TYPE_ERROR);
  TASK_CHECK(msg_has("FFI domain revoked"));
  TASK_CHECK(H.add_calls == 1);
  clear_error();

  /* Another domain keeps working, and the default domain is unrevocable. */
  TASK_CHECK(mjs_ffi_domain_select(mjs, b) == MJS_OK);
  TASK_CHECK(apply2(fb, 7, 8, &res) == MJS_OK && mjs_get_int(mjs, res) == 15);
  TASK_CHECK(H.add_calls == 2);

  /* Revoking the default domain is rejected. */
  TASK_CHECK(mjs_ffi_domain_revoke(mjs, NULL) == MJS_TYPE_ERROR);
  /* Revocation is idempotent. */
  TASK_CHECK(mjs_ffi_domain_revoke(mjs, a) == MJS_OK);
  /* A revoked handle cannot be selected again. */
  TASK_CHECK(mjs_ffi_domain_select(mjs, a) == MJS_TYPE_ERROR);
  TASK_CHECK(mjs_ffi_domain_select(mjs, NULL) == MJS_OK);

  /* Default-domain binding still works after revoking a custom domain. */
  TASK_CHECK(run("let fd = ffi('int d_add(int,int)'); let r = fd(9,10)") ==
              MJS_OK);
  TASK_CHECK(mjs_get_int(mjs, global("r")) == 19);
  TASK_CHECK(H.add_calls == 3);

  mjs_destroy(mjs);
  return 0;
}

static int case_binding_resolver_and_domain_capture(void) {
  struct mjs *mjs = new_vm();
  struct mjs_ffi_domain *a, *b;
  mjs_val_t fa = U, fb = U, res = U;
  int resolves_before;

  TASK_CHECK(mjs != NULL);
  harness_reset(mjs);
  a = mjs_ffi_domain_create(mjs);
  b = mjs_ffi_domain_create(mjs);
  TASK_CHECK(a != NULL && b != NULL);

  TASK_CHECK(mjs_ffi_domain_select(mjs, a) == MJS_OK);
  TASK_CHECK(run("let fa = ffi('int d_add(int,int)')") == MJS_OK);
  fa = global_owned("fa");

  /* Switching the resolver affects only future bindings. */
  H.resolver_enabled = 0;
  resolves_before = H.resolve_calls;
  TASK_CHECK(run("let r = fa(20,22)") == MJS_OK);
  TASK_CHECK(mjs_get_int(mjs, global("r")) == 42);
  TASK_CHECK(H.resolve_calls == resolves_before);
  TASK_CHECK(H.add_calls == 1);

  /* New binding with a disabled resolver fails, but does not revoke anything. */
  TASK_CHECK(run("let nope = ffi('int d_add(int,int)')") == MJS_TYPE_ERROR);
  TASK_CHECK(run("fa(1,1)") == MJS_OK && H.add_calls == 2);
  H.resolver_enabled = 1;

  /* The two bindings belong to different domains. */
  TASK_CHECK(mjs_ffi_domain_select(mjs, b) == MJS_OK);
  TASK_CHECK(run("let fb = ffi('int d_add(int,int)')") == MJS_OK);
  fb = global_owned("fb");

  /* A host resolver change must not reach already captured bindings: both
   * were bound while the resolver was enabled, so A still works now. */
  H.resolver_enabled = 0;
  resolves_before = H.resolve_calls;
  TASK_CHECK(apply2(fa, 1, 2, &res) == MJS_OK && mjs_get_int(mjs, res) == 3);
  TASK_CHECK(H.resolve_calls == resolves_before);
  H.resolver_enabled = 1;

  /* Revoking B must not disable A's binding. */
  TASK_CHECK(mjs_ffi_domain_revoke(mjs, b) == MJS_OK);
  TASK_CHECK(apply2(fa, 3, 4, &res) == MJS_OK && mjs_get_int(mjs, res) == 7);
  TASK_CHECK(apply2(fb, 3, 4, &res) == MJS_TYPE_ERROR);
  clear_error();

  /* Then revoke A: its cached binding is refused even with resolver enabled. */
  TASK_CHECK(mjs_ffi_domain_revoke(mjs, a) == MJS_OK);
  TASK_CHECK(apply2(fa, 3, 4, &res) == MJS_TYPE_ERROR);
  TASK_CHECK(msg_has("FFI domain revoked"));
  clear_error();

  /* Binding while the selected domain is revoked fails before resolver
   * lookup; selecting NULL resumes normal default binding. */
  TASK_CHECK(mjs_ffi_domain_select(mjs, a) == MJS_TYPE_ERROR);
  resolves_before = H.resolve_calls;
  {
    int before_bind_calls = H.resolve_calls;
    TASK_CHECK(mjs_ffi_domain_select(mjs, NULL) == MJS_OK);
    TASK_CHECK(run("let fd = ffi('int d_add(int,int)')") == MJS_OK);
    TASK_CHECK(H.resolve_calls == before_bind_calls + 1);
    TASK_CHECK(resolves_before <= H.resolve_calls);
  }
  TASK_CHECK(run("let r = fd(4,5)") == MJS_OK && mjs_get_int(mjs, global("r")) == 9);
  TASK_CHECK(mjs_ffi_domain_create(mjs) != NULL);

  mjs_destroy(mjs);
  return 0;
}

static int case_binding_cross_vm(void) {
  struct mjs *vm1 = new_vm(), *vm2;
  struct mjs_ffi_domain *a1, *a2;
  mjs_val_t res = U;

  TASK_CHECK(vm1 != NULL);
  harness_reset(vm1);
  a1 = mjs_ffi_domain_create(vm1);
  TASK_CHECK(a1 != NULL);

  vm2 = mjs_create();
  TASK_CHECK(vm2 != NULL);
  mjs_set_ffi_resolver(vm2, resolver);
  H.mjs = vm1;
  a2 = mjs_ffi_domain_create(vm2);
  TASK_CHECK(a2 != NULL);

  /* A handle owned by another live VM is rejected without state changes. */
  TASK_CHECK(mjs_ffi_domain_select(vm2, a1) == MJS_TYPE_ERROR);
  TASK_CHECK(mjs_ffi_domain_revoke(vm2, a1) == MJS_TYPE_ERROR);
  TASK_CHECK(mjs_ffi_domain_select(vm1, a2) == MJS_TYPE_ERROR);

  /* The rejected revoke left a1 active on its owner. */
  TASK_CHECK(mjs_ffi_domain_select(vm1, a1) == MJS_OK);
  TASK_CHECK(mjs_exec(vm1, "let f1 = ffi('int d_add(int,int)')", &res) == MJS_OK);
  TASK_CHECK(apply2(global_owned("f1"), 1, 2, &res) == MJS_OK);

  /* vm2 still binds normally in its own default domain. */
  TASK_CHECK(mjs_ffi_domain_select(vm2, NULL) == MJS_OK);
  TASK_CHECK(mjs_exec(vm2, "let f2 = ffi('int d_add(int,int)'); let r2 = f2(3,4)",
                      &res) == MJS_OK);
  TASK_CHECK(mjs_get_int(vm2, mjs_get(vm2, mjs_get_global(vm2), "r2", 2)) == 7);

  /* Revoking a2 on its owner works; cross-VM revoke still fails. */
  TASK_CHECK(mjs_ffi_domain_revoke(vm2, a2) == MJS_OK);
  TASK_CHECK(mjs_ffi_domain_revoke(vm1, a2) == MJS_TYPE_ERROR);

  mjs_destroy(vm2);
  mjs_destroy(vm1);
  return 0;
}

/* --- callbacks group ---------------------------------------------------- */

static int case_callbacks_same_pair_two_domains(void) {
  struct mjs *mjs = new_vm();
  struct mjs_ffi_domain *a, *b;
  int (*ca)(int, void *), (*cb)(int, void *);
  mjs_val_t res = U;

  TASK_CHECK(mjs != NULL);
  harness_reset(mjs);
  a = mjs_ffi_domain_create(mjs);
  b = mjs_ffi_domain_create(mjs);
  TASK_CHECK(a != NULL && b != NULL);

  TASK_CHECK(mjs_ffi_domain_select(mjs, a) == MJS_OK);
  TASK_CHECK(run("let hits = 0;"
                 "function cb(x,u){ hits = hits + 1; return x + u; }"
                 "let ra = ffi('void d_save0(int(*)(int,userdata),userdata)');"
                 "ra(cb,5)") == MJS_OK);
  TASK_CHECK(mjs_ffi_domain_select(mjs, b) == MJS_OK);
  TASK_CHECK(run("let rb = ffi('void d_save1(int(*)(int,userdata),userdata)');"
                 "rb(cb,7)") == MJS_OK);

  ca = (int (*)(int, void *)) H.saved[0];
  cb = (int (*)(int, void *)) H.saved[1];
  TASK_CHECK(ca != NULL && cb != NULL);

  /* Same JS function + different userdata through two domains. */
  TASK_CHECK(ca(10, H.ud[0]) == 15);
  TASK_CHECK(cb(10, H.ud[1]) == 17);
  TASK_CHECK(run("let h = hits") == MJS_OK && mjs_get_int(mjs, global("h")) == 2);

  TASK_CHECK(mjs_ffi_domain_revoke(mjs, a) == MJS_OK);
  /* Revoked side is inert: no JS entry, zero int result. */
  TASK_CHECK(ca(20, H.ud[0]) == 0);
  TASK_CHECK(run("hits") == MJS_OK && mjs_get_int(mjs, global("hits")) == 2);
  /* Independent side continues to work. */
  TASK_CHECK(cb(20, H.ud[1]) == 27);
  TASK_CHECK(run("hits") == MJS_OK && mjs_get_int(mjs, global("hits")) == 3);

  /* Revoking B too leaves the default domain untouched. */
  TASK_CHECK(mjs_ffi_domain_revoke(mjs, b) == MJS_OK);
  TASK_CHECK(cb(30, H.ud[1]) == 0);
  TASK_CHECK(mjs_ffi_domain_select(mjs, NULL) == MJS_OK);
  TASK_CHECK(run("let d = ffi('int d_add(int,int)'); let rd = d(4,5)") == MJS_OK);
  TASK_CHECK(mjs_get_int(mjs, global("rd")) == 9 && H.add_calls == 1);
  (void) res;

  mjs_destroy(mjs);
  return 0;
}

static int case_callbacks_zero_returns(void) {
  struct mjs *mjs = new_vm();
  struct mjs_ffi_domain *a;
  int (*ci)(int, void *), (*cb)(int, void *), (*cv)(int, void *);
  int hits_before;

  TASK_CHECK(mjs != NULL);
  harness_reset(mjs);
  a = mjs_ffi_domain_create(mjs);
  TASK_CHECK(a != NULL);

  TASK_CHECK(mjs_ffi_domain_select(mjs, a) == MJS_OK);
  TASK_CHECK(run("let hits = 0;"
                 "function fi(x,u){ hits = hits + 1; return x + u; }"
                 "function fb(x,u){ hits = hits + 1; return true; }"
                 "function fv(x,u){ hits = hits + 1; }"
                 "let ri = ffi('void d_save0(int(*)(int,userdata),userdata)');"
                 "let rb = ffi('void d_save1(bool(*)(int,userdata),userdata)');"
                 "let rv = ffi('void d_save2(void(*)(int,userdata),userdata)');"
                 "ri(fi,11); rb(fb,0); rv(fv,0)") == MJS_OK);

  ci = (int (*)(int, void *)) H.saved[0];
  cb = (int (*)(int, void *)) H.saved[1];
  cv = (int (*)(int, void *)) H.saved[2];
  TASK_CHECK(ci != NULL && cb != NULL && cv != NULL);

  TASK_CHECK(ci(4, H.ud[0]) == 15);
  TASK_CHECK(cb(0, H.ud[1]) == 1);
  TASK_CHECK(cv(0, H.ud[2]) == 0);
  TASK_CHECK(run("let h = hits") == MJS_OK && mjs_get_int(mjs, global("h")) == 3);

  TASK_CHECK(mjs_ffi_domain_revoke(mjs, a) == MJS_OK);
  hits_before = H.hits;
  TASK_CHECK(run("hits") == MJS_OK);
  hits_before = mjs_get_int(mjs, global("hits"));

  TASK_CHECK(ci(4, H.ud[0]) == 0);
  TASK_CHECK(cb(0, H.ud[1]) == 0);
  TASK_CHECK(cv(0, H.ud[2]) == 0);
  TASK_CHECK(run("hits") == MJS_OK);
  TASK_CHECK(mjs_get_int(mjs, global("hits")) == hits_before);
  /* A later allowed operation still works. */
  TASK_CHECK(mjs_ffi_domain_select(mjs, NULL) == MJS_OK);
  TASK_CHECK(run("let ok = 1 + 1") == MJS_OK);

  mjs_destroy(mjs);
  return 0;
}

static int case_callbacks_gc_and_unreachable(void) {
  struct mjs *mjs = new_vm();
  struct mjs_ffi_domain *a, *b;
  int (*ca)(int, void *), (*cb)(int, void *);

  TASK_CHECK(mjs != NULL);
  harness_reset(mjs);
  a = mjs_ffi_domain_create(mjs);
  b = mjs_ffi_domain_create(mjs);
  TASK_CHECK(a != NULL && b != NULL);

  TASK_CHECK(mjs_ffi_domain_select(mjs, a) == MJS_OK);
  TASK_CHECK(run("let hits = 0;"
                 "function cb(x,u){ hits = hits + 1; return x + u; }"
                 "let ra = ffi('void d_save0(int(*)(int,userdata),userdata)');"
                 "ra(cb,5)") == MJS_OK);
  TASK_CHECK(mjs_ffi_domain_select(mjs, b) == MJS_OK);
  TASK_CHECK(run("let rb = ffi('void d_save1(int(*)(int,userdata),userdata)');"
                 "rb(cb,7)") == MJS_OK);

  ca = (int (*)(int, void *)) H.saved[0];
  cb = (int (*)(int, void *)) H.saved[1];
  TASK_CHECK(ca != NULL && cb != NULL);

  /* Drop all script references to the bindings, the function and data. */
  TASK_CHECK(run("ra = undefined; rb = undefined; cb = undefined;"
                 "hits = 0") == MJS_OK);
  mjs_gc(mjs, 1);
  /* Retained pointers still enter JS: cbargs list is a GC root. */
  TASK_CHECK(ca(10, H.ud[0]) == 15);
  TASK_CHECK(cb(10, H.ud[1]) == 17);
  TASK_CHECK(run("hits") == MJS_OK && mjs_get_int(mjs, global("hits")) == 2);

  TASK_CHECK(mjs_ffi_domain_revoke(mjs, a) == MJS_OK);
  mjs_gc(mjs, 1);
  TASK_CHECK(ca(20, H.ud[0]) == 0);
  TASK_CHECK(run("hits") == MJS_OK && mjs_get_int(mjs, global("hits")) == 2);
  TASK_CHECK(cb(20, H.ud[1]) == 27);
  TASK_CHECK(run("hits") == MJS_OK && mjs_get_int(mjs, global("hits")) == 3);

  mjs_destroy(mjs);
  return 0;
}

/* --- reentrant group ---------------------------------------------------- */

static int case_reentrant_midflight_revoke(void) {
  struct mjs *mjs = new_vm();
  struct mjs_ffi_domain *a, *b;
  mjs_val_t add = U, res = U;
  int hits_before;

  TASK_CHECK(mjs != NULL);
  harness_reset(mjs);
  a = mjs_ffi_domain_create(mjs);
  b = mjs_ffi_domain_create(mjs);
  TASK_CHECK(a != NULL && b != NULL);

  /* A-side callback: revoke A, then re-enter a pre-bound A function. */
  TASK_CHECK(mjs_ffi_domain_select(mjs, a) == MJS_OK);
  TASK_CHECK(run("let hits = 0;"
                 "let add = ffi('int d_add(int,int)');"
                 "let rev = ffi('int d_revoke_self(int)');"
                 "function cba(x,u){ hits = hits + 1; rev(0); add(1,1);"
                 " hits = hits + 10; return 0; }"
                 "let ra = ffi('void d_save0(int(*)(int,userdata),userdata)');"
                 "ra(cba,3)") == MJS_OK);
  add = global_owned("add");

  /* B-side callback: revoke B, then finish normally; in-flight success is
   * not retroactively denied. */
  TASK_CHECK(mjs_ffi_domain_select(mjs, b) == MJS_OK);
  TASK_CHECK(run("let revb = ffi('int d_revoke_self(int)');"
                 "function cbb(x,u){ hits = hits + 100; revb(0);"
                 " hits = hits + 1000; return 77; }"
                 "let rb = ffi('void d_save1(int(*)(int,userdata),userdata)');"
                 "rb(cbb,4)") == MJS_OK);

  H.revoke_target = a;
  TASK_CHECK(((int (*)(int, void *)) H.saved[0])(5, H.ud[0]) == 0);
  TASK_CHECK(H.add_calls == 0);
  TASK_CHECK(run("hits") == MJS_OK && mjs_get_int(mjs, global("hits")) == 1);

  H.revoke_target = b;
  TASK_CHECK(((int (*)(int, void *)) H.saved[1])(5, H.ud[1]) == 77);
  TASK_CHECK(run("hits") == MJS_OK && mjs_get_int(mjs, global("hits")) == 1101);

  /* The revocation took effect immediately for later re-entries. */
  TASK_CHECK(mjs_ffi_domain_select(mjs, a) == MJS_TYPE_ERROR);
  TASK_CHECK(mjs_ffi_domain_select(mjs, b) == MJS_TYPE_ERROR);

  /* Both retained callbacks are now inert and leave counters alone. */
  hits_before = 1101;
  TASK_CHECK(((int (*)(int, void *)) H.saved[0])(5, H.ud[0]) == 0);
  TASK_CHECK(((int (*)(int, void *)) H.saved[1])(5, H.ud[1]) == 0);
  TASK_CHECK(run("hits") == MJS_OK && mjs_get_int(mjs, global("hits")) == hits_before);

  /* The callback failure was contained: normal calls still work. */
  TASK_CHECK(apply2(add, 2, 2, &res) == MJS_TYPE_ERROR);
  TASK_CHECK(msg_has("FFI domain revoked"));
  clear_error();
  TASK_CHECK(mjs_ffi_domain_select(mjs, NULL) == MJS_OK);
  TASK_CHECK(run("let d = ffi('int d_add(int,int)'); let rd = d(6,7)") == MJS_OK);
  TASK_CHECK(mjs_get_int(mjs, global("rd")) == 13 && H.add_calls == 1);

  mjs_destroy(mjs);
  return 0;
}

static int case_reentrant_binding_after_revoke(void) {
  struct mjs *mjs = new_vm();
  struct mjs_ffi_domain *a, *b;
  int resolves_before;
  mjs_val_t res = U;

  TASK_CHECK(mjs != NULL);
  harness_reset(mjs);
  a = mjs_ffi_domain_create(mjs);
  b = mjs_ffi_domain_create(mjs);
  TASK_CHECK(a != NULL && b != NULL);

  TASK_CHECK(mjs_ffi_domain_select(mjs, b) == MJS_OK);
  TASK_CHECK(run("let bfun = ffi('int d_b(int)')") == MJS_OK);

  TASK_CHECK(mjs_ffi_domain_select(mjs, a) == MJS_OK);
  TASK_CHECK(run("let hits = 0; let made = null;"
                 "let rev = ffi('int d_revoke_self(int)');"
                 "function cba(x,u){"
                 "  hits = hits + 1;"
                 "  rev(0);"
                 "  bfun(4);" /* B-domain binding still allowed */
                 "  hits = hits + 10;"
                 "  made = ffi('int d_add(int,int)');"
                 "  hits = hits + 100;"
                 "  return 0; }"
                 "let ra = ffi('void d_save0(int(*)(int,userdata),userdata)');"
                 "ra(cba,3)") == MJS_OK);

  /* Host selects the other domain: the callback must still inherit A. */
  TASK_CHECK(mjs_ffi_domain_select(mjs, b) == MJS_OK);
  H.revoke_target = a;
  resolves_before = H.resolve_calls;
  TASK_CHECK(((int (*)(int, void *)) H.saved[0])(5, H.ud[0]) == 0);
  /* The new binding was rejected before resolver lookup; `hits + 100`
   * was not reached because ffi() failed. */
  TASK_CHECK(H.resolve_calls == resolves_before);
  TASK_CHECK(run("hits") == MJS_OK && mjs_get_int(mjs, global("hits")) == 11);
  TASK_CHECK(H.b_calls == 1);
  TASK_CHECK(H.add_calls == 0);
  TASK_CHECK(mjs_is_null(global("made")));

  /* B remains healthy, so the rejection did not disable another domain. */
  TASK_CHECK(apply2(global_owned("bfun"), 9, 0, &res) == MJS_TYPE_ERROR);
  clear_error();
  TASK_CHECK(run("let b2 = bfun(9)") == MJS_OK && mjs_get_int(mjs, global("b2")) == 10);

  mjs_destroy(mjs);
  return 0;
}

static int case_reentrant_nested_restores_origin(void) {
  struct mjs *mjs = new_vm();
  struct mjs_ffi_domain *a, *b;
  mjs_val_t made = U, inner = U, res = U;
  int hits_before;

  TASK_CHECK(mjs != NULL);
  harness_reset(mjs);
  a = mjs_ffi_domain_create(mjs);
  b = mjs_ffi_domain_create(mjs);
  TASK_CHECK(a != NULL && b != NULL);

  TASK_CHECK(mjs_ffi_domain_select(mjs, a) == MJS_OK);
  TASK_CHECK(run("let hits = 0; let made = null;"
                 "let callb = ffi('int d_call1(int)');"
                 "let callf = ffi('int d_call2(int)');"
                 "function cba(x,u){"
                 "  hits = hits + 10;"
                 "  callb(x);"   /* nested B callback, success */
                 "  hits = hits + 20;"
                 "  callf(x);"   /* nested B callback, JS failure */
                 "  hits = hits + 30;"
                 "  made = ffi('int d_add(int,int)');"
                 "  hits = hits + 100;"
                 "  return 0; }"
                 "let ra = ffi('void d_save0(int(*)(int,userdata),userdata)');"
                 "ra(cba,1)") == MJS_OK);

  TASK_CHECK(mjs_ffi_domain_select(mjs, b) == MJS_OK);
  TASK_CHECK(run("let inner = null;"
                 "function cbb(x,u){ hits = hits + 1;"
                 " inner = ffi('int d_add(int,int)'); return x + u; }"
                 "function cbfail(x,u){ hits = hits + 2; missing_fn(); return 0; }"
                 "let rb = ffi('void d_save1(int(*)(int,userdata),userdata)');"
                 "let rf = ffi('void d_save2(int(*)(int,userdata),userdata)');"
                 "rb(cbb,2); rf(cbfail,3)") == MJS_OK);

  /* Invoke outer A callback from C while B is the host selection. */
  TASK_CHECK(((int (*)(int, void *)) H.saved[0])(4, H.ud[0]) == 0);
  TASK_CHECK(run("hits") == MJS_OK);
  /* +10, +1 (nested success), +20, +2 (nested failure, contained), +30,
   * +100 (outer continues after nested failure). */
  TASK_CHECK(mjs_get_int(mjs, global("hits")) == 163);
  TASK_CHECK(H.add_calls == 0);

  made = global_owned("made");
  inner = global_owned("inner");

  /* The binding made after the nested callback returned belongs to A. */
  TASK_CHECK(apply2(made, 2, 3, &res) == MJS_OK && mjs_get_int(mjs, res) == 5);
  /* The binding made *inside* the nested B callback belongs to B. */
  TASK_CHECK(apply2(inner, 4, 5, &res) == MJS_OK && mjs_get_int(mjs, res) == 9);
  TASK_CHECK(H.add_calls == 2);

  /* Revoke A: the outer binding dies, the nested-origin binding survives. */
  TASK_CHECK(mjs_ffi_domain_revoke(mjs, a) == MJS_OK);
  TASK_CHECK(apply2(made, 6, 7, &res) == MJS_TYPE_ERROR);
  TASK_CHECK(msg_has("FFI domain revoked"));
  clear_error();
  TASK_CHECK(apply2(inner, 6, 7, &res) == MJS_OK && mjs_get_int(mjs, res) == 13);

  /* Inert retained callback after revocation. */
  hits_before = 163;
  TASK_CHECK(((int (*)(int, void *)) H.saved[0])(8, H.ud[0]) == 0);
  TASK_CHECK(run("hits") == MJS_OK && mjs_get_int(mjs, global("hits")) == hits_before);
  TASK_CHECK(run("let ok = 1 + 1") == MJS_OK);

  mjs_destroy(mjs);
  return 0;
}

/* --- lifetime group ----------------------------------------------------- */

static int case_lifetime_recovery_after_revoke(void) {
  struct mjs *mjs = new_vm();
  struct mjs_ffi_domain *a, *b;
  mjs_val_t fa = U, fb = U, res = U;

  TASK_CHECK(mjs != NULL);
  harness_reset(mjs);
  a = mjs_ffi_domain_create(mjs);
  b = mjs_ffi_domain_create(mjs);
  TASK_CHECK(a != NULL && b != NULL);

  TASK_CHECK(mjs_ffi_domain_select(mjs, a) == MJS_OK);
  TASK_CHECK(run("let fa = ffi('int d_add(int,int)')") == MJS_OK);
  fa = global_owned("fa");
  TASK_CHECK(mjs_ffi_domain_select(mjs, b) == MJS_OK);
  TASK_CHECK(run("let fb = ffi('int d_add(int,int)')") == MJS_OK);
  fb = global_owned("fb");

  TASK_CHECK(mjs_ffi_domain_revoke(mjs, a) == MJS_OK);

  /* Failure comes back through mjs_apply with the documented error. */
  TASK_CHECK(apply2(fa, 1, 2, &res) == MJS_TYPE_ERROR);
  TASK_CHECK(msg_has("FFI domain revoked"));
  TASK_CHECK(mjs_strerror(mjs, MJS_TYPE_ERROR) != NULL);
  /* The host may clear the reported error before the next unrelated call. */
  clear_error();
  TASK_CHECK(mjs_strerror(mjs, MJS_OK) != NULL);
  TASK_CHECK(apply2(fb, 2, 3, &res) == MJS_OK && mjs_get_int(mjs, res) == 5);
  TASK_CHECK(H.add_calls == 1);

  /* A failed script call is followed by a successful allowed operation. */
  TASK_CHECK(run("fa(1,1)") == MJS_TYPE_ERROR);
  TASK_CHECK(run("let ok = fb(3,4)") == MJS_OK);
  TASK_CHECK(mjs_get_int(mjs, global("ok")) == 7 && H.add_calls == 2);

  /* Same through Function.apply. */
  TASK_CHECK(run("fa.apply(null,[1,1])") == MJS_TYPE_ERROR);
  TASK_CHECK(run("let ok2 = fb(5,6)") == MJS_OK);
  TASK_CHECK(mjs_get_int(mjs, global("ok2")) == 11 && H.add_calls == 3);

  /* C apply of a non-revoked binding still works after all that. */
  TASK_CHECK(apply2(fb, 7, 8, &res) == MJS_OK && mjs_get_int(mjs, res) == 15);
  TASK_CHECK(H.add_calls == 4);

  mjs_destroy(mjs);
  return 0;
}

static int case_lifetime_error_state_isolation(void) {
  struct mjs *mjs = new_vm();
  struct mjs_ffi_domain *a, *b;
  mjs_val_t fa = U, res = U;
  char *pending;
  size_t pending_len;

  TASK_CHECK(mjs != NULL);
  harness_reset(mjs);
  a = mjs_ffi_domain_create(mjs);
  b = mjs_ffi_domain_create(mjs);
  TASK_CHECK(a != NULL && b != NULL);

  TASK_CHECK(mjs_ffi_domain_select(mjs, a) == MJS_OK);
  TASK_CHECK(run("let hits = 0;"
                 "function cb(x,u){ hits = hits + 1; return x + u; }"
                 "let fa = ffi('int d_add(int,int)');"
                 "let r = ffi('void d_save0(int(*)(int,userdata),userdata)');"
                 "r(cb,1)") == MJS_OK);
  fa = global_owned("fa");

  /* Register a failing callback in the default domain ahead of time, so that
   * invoking it later does not go through mjs_exec (which would reset the
   * pending error on its own). */
  TASK_CHECK(mjs_ffi_domain_select(mjs, NULL) == MJS_OK);
  TASK_CHECK(run("let r2 = ffi('void d_save1(int(*)(int,userdata),userdata)');"
                 "function bad(x,u){ missing_fn(); return 0; }"
                 "r2(bad,0)") == MJS_OK);
  TASK_CHECK(H.saved[1] != NULL);

  /* Establish an unrelated pending host error. */
  TASK_CHECK(mjs_set_errorf(mjs, MJS_TYPE_ERROR, "host pending") == MJS_TYPE_ERROR);
  pending = strdup(mjs_strerror(mjs, MJS_TYPE_ERROR));
  TASK_CHECK(pending != NULL);
  pending_len = strlen(pending);

  /* Domain management calls report their own status without clobbering it. */
  TASK_CHECK(mjs_ffi_domain_create(mjs) != NULL);
  TASK_CHECK(mjs_ffi_domain_select(mjs, NULL) == MJS_OK);
  TASK_CHECK(mjs_ffi_domain_select(mjs, a) == MJS_OK);
  TASK_CHECK(mjs_ffi_domain_revoke(mjs, b) == MJS_OK);
  TASK_CHECK(mjs_ffi_domain_revoke(mjs, b) == MJS_OK);
  TASK_CHECK(strlen(mjs_strerror(mjs, MJS_TYPE_ERROR)) == pending_len);
  TASK_CHECK(strcmp(mjs_strerror(mjs, MJS_TYPE_ERROR), pending) == 0);

  /* Revoke A, then a late retained callback must not disturb the error. */
  TASK_CHECK(mjs_ffi_domain_revoke(mjs, a) == MJS_OK);
  TASK_CHECK(((int (*)(int, void *)) H.saved[0])(5, H.ud[0]) == 0);
  TASK_CHECK(strcmp(mjs_strerror(mjs, MJS_TYPE_ERROR), pending) == 0);

  /* A failing callback is contained too: the error from `bad` must not leak
   * into the host's pending error. */
  TASK_CHECK(strcmp(mjs_strerror(mjs, MJS_TYPE_ERROR), pending) == 0);
  TASK_CHECK(((int (*)(int, void *)) H.saved[1])(5, H.ud[1]) == 0);
  TASK_CHECK(strcmp(mjs_strerror(mjs, MJS_TYPE_ERROR), pending) == 0);

  /* Cleaning up the pending error leaves a usable VM. */
  clear_error();
  TASK_CHECK(apply2(fa, 3, 4, &res) == MJS_TYPE_ERROR); /* A revoked */
  TASK_CHECK(msg_has("FFI domain revoked"));
  clear_error();
  /* Selecting NULL resumes default binding after the selected domain was
   * revoked. */
  TASK_CHECK(mjs_ffi_domain_select(mjs, NULL) == MJS_OK);
  TASK_CHECK(run("let d = ffi('int d_add(int,int)'); let rd = d(8,9)") == MJS_OK);
  TASK_CHECK(mjs_get_int(mjs, global("rd")) == 17 && H.add_calls == 1);

  free(pending);
  mjs_destroy(mjs);
  return 0;
}

static int case_lifetime_cb_free_cross_domain(void) {
  struct mjs *mjs = new_vm();
  struct mjs_ffi_domain *a, *b;
  mjs_val_t res = U;

  TASK_CHECK(mjs != NULL);
  harness_reset(mjs);
  a = mjs_ffi_domain_create(mjs);
  b = mjs_ffi_domain_create(mjs);
  TASK_CHECK(a != NULL && b != NULL);

  TASK_CHECK(mjs_ffi_domain_select(mjs, a) == MJS_OK);
  TASK_CHECK(run("let hits = 0;"
                 "function cb(x,u){ hits = hits + 1; return x + u; }"
                 "let ra = ffi('void d_save0(int(*)(int,userdata),userdata)');"
                 "ra(cb,9)") == MJS_OK);
  TASK_CHECK(mjs_ffi_domain_select(mjs, b) == MJS_OK);
  TASK_CHECK(run("let rb = ffi('void d_save1(int(*)(int,userdata),userdata)');"
                 "rb(cb,9)") == MJS_OK);

  /* Explicit free releases matching records from both domains. */
  TASK_CHECK(run("let freed = ffi_cb_free(cb,9)") == MJS_OK);
  TASK_CHECK(mjs_get_int(mjs, global("freed")) == 1);
  /* A non-matching pair reports 0. */
  TASK_CHECK(run("let freed2 = ffi_cb_free(cb,123)") == MJS_OK);
  TASK_CHECK(mjs_get_int(mjs, global("freed2")) == 0);

  /* Rebinding after the free works and keeps domain isolation. */
  TASK_CHECK(mjs_ffi_domain_select(mjs, a) == MJS_OK);
  TASK_CHECK(run("let ra2 = ffi('void d_save0(int(*)(int,userdata),userdata)');"
                 "ra2(cb,1)") == MJS_OK);
  TASK_CHECK(H.saved[0] != NULL);
  TASK_CHECK(((int (*)(int, void *)) H.saved[0])(10, H.ud[0]) == 11);
  TASK_CHECK(mjs_ffi_domain_revoke(mjs, a) == MJS_OK);
  TASK_CHECK(((int (*)(int, void *)) H.saved[0])(10, H.ud[0]) == 0);
  TASK_CHECK(run("hits") == MJS_OK && mjs_get_int(mjs, global("hits")) == 1);

  TASK_CHECK(mjs_ffi_domain_select(mjs, NULL) == MJS_OK);
  TASK_CHECK(run("let d = ffi('int d_add(int,int)'); let rd = d(1,2)") == MJS_OK);
  TASK_CHECK(mjs_get_int(mjs, global("rd")) == 3 && H.add_calls == 1);
  (void) res;

  mjs_destroy(mjs);
  return 0;
}

const struct task_case task_cases[] = {
    {"binding", "select_revoke_invocations", case_binding_select_revoke},
    {"binding", "resolver_and_domain_capture", case_binding_resolver_and_domain_capture},
    {"binding", "cross_vm_handles", case_binding_cross_vm},
    {"callbacks", "same_pair_two_domains", case_callbacks_same_pair_two_domains},
    {"callbacks", "zero_returns_by_type", case_callbacks_zero_returns},
    {"callbacks", "gc_and_unreachable", case_callbacks_gc_and_unreachable},
    {"reentrant", "midflight_revoke", case_reentrant_midflight_revoke},
    {"reentrant", "binding_after_revoke", case_reentrant_binding_after_revoke},
    {"reentrant", "nested_restores_origin", case_reentrant_nested_restores_origin},
    {"lifetime", "recovery_after_revoke", case_lifetime_recovery_after_revoke},
    {"lifetime", "error_state_isolation", case_lifetime_error_state_isolation},
    {"lifetime", "cb_free_cross_domain", case_lifetime_cb_free_cross_domain},
};

const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
