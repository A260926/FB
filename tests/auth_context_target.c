/*
 * auth_context_target.c - C regression suite for
 * mbedtls_ssl_set_authentication_context().
 *
 * Uses task_support/check.h assertions and case registration as consumed by
 * task_support/driver.c. All TLS traffic runs through the in-memory fixture
 * examples/local_tls.c (real Mbed TLS records over fragmented memory
 * transports, runtime-generated certificate, no sockets or key files).
 *
 * Groups:
 *   binding      - label/candidate matching for TLS 1.2 session IDs and
 *                  TLS 1.3 tickets, mismatch rejection before bytes,
 *                  bound/unbound in both directions, hostname guard retained
 *   persistence  - save/load and session-copy ownership preserve binding,
 *                  size probes, truncation / impossible-length / legacy
 *                  header rejection with object reuse
 *   lifecycle    - setter validation and raw copy semantics, both
 *                  setter/import orders, freeze after ClientHello start and
 *                  after completion, reset/unbind/rebind, legacy unbound
 *                  resumption
 */
#define MBEDTLS_ALLOW_PRIVATE_ACCESS

#include "task_support/check.h"
#include "local_tls.h"
#include "mbedtls/ssl.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Internal session-copy entry point (declared in library/ssl_misc.h).
 * Declared here to keep the task build's include flags unchanged. */
extern int mbedtls_ssl_session_copy(mbedtls_ssl_session *dst,
                                   const mbedtls_ssl_session *src);

static const unsigned char LABEL_A[] = { 0x41, 0x00, 0x47 };
#define LABEL_A_LEN 3
static const unsigned char LABEL_B[] = { 0x42, 0x00, 0x47 };
#define LABEL_B_LEN 3

struct auth_env {
    struct local_world world;
    struct local_pair *pair;
    int world_ready;
};

static int env_init(struct auth_env *e, int version)
{
    memset(e, 0, sizeof(*e));
    e->pair = calloc(1, sizeof(*e->pair));
    if (e->pair == NULL) {
        return -1;
    }
    if (local_world_init(&e->world, version) != 0) {
        free(e->pair);
        e->pair = NULL;
        return -1;
    }
    e->world_ready = 1;
    if (local_pair_init(&e->world, e->pair) != 0) {
        local_world_free(&e->world);
        e->world_ready = 0;
        free(e->pair);
        e->pair = NULL;
        return -1;
    }
    return 0;
}

static void env_free(struct auth_env *e)
{
    if (e == NULL) {
        return;
    }
    if (e->pair != NULL) {
        local_pair_free(e->pair);
        free(e->pair);
        e->pair = NULL;
    }
    if (e->world_ready) {
        local_world_free(&e->world);
        e->world_ready = 0;
    }
}

/* Free the current pair and create a fresh client/server pair on the same
 * world/configuration. */
static int env_renew_pair(struct auth_env *e)
{
    local_pair_free(e->pair);
    return local_pair_init(&e->world, e->pair);
}

static int binding_matches(const mbedtls_ssl_session *s,
                           const unsigned char *label, size_t len)
{
    return s->auth_context_len == (unsigned char) len &&
           (len == 0 || memcmp(s->auth_context, label, len) == 0);
}

/* Full labeled handshake plus data round-trip on the env's current pair. */
static int do_full_labeled(struct auth_env *e,
                           const unsigned char *label, size_t len)
{
    if (mbedtls_ssl_set_authentication_context(&e->pair->client,
                                               label, len) != 0) {
        return -1;
    }
    if (local_pair_handshake(e->pair) != 0) {
        return -2;
    }
    if (mbedtls_ssl_get_verify_result(&e->pair->client) != 0) {
        return -3;
    }
    if (local_pair_exchange(e->pair) != 0) {
        return -4;
    }
    return 0;
}

/* Export the env's current client session and save/load it into *out so the
 * caller gets an independent persisted candidate. */
static int export_roundtrip(struct auth_env *e, mbedtls_ssl_session *out)
{
    mbedtls_ssl_session tmp;
    int rc;
    mbedtls_ssl_session_init(&tmp);
    if (mbedtls_ssl_get_session(&e->pair->client, &tmp) != 0) {
        mbedtls_ssl_session_free(&tmp);
        return -1;
    }
    rc = local_roundtrip(&tmp, out);
    mbedtls_ssl_session_free(&tmp);
    return rc;
}

/* Build a self-contained persisted session created under the given label. */
static int make_bound_restored(int version, const unsigned char *label,
                               size_t len, mbedtls_ssl_session *out)
{
    struct auth_env e;
    int rc;
    mbedtls_ssl_session_init(out);
    if (env_init(&e, version) != 0) {
        return -1;
    }
    rc = do_full_labeled(&e, label, len);
    if (rc == 0) {
        rc = export_roundtrip(&e, out);
    }
    env_free(&e);
    return rc;
}

/* Build a self-contained persisted session from an unlabeled full handshake. */
static int make_unbound_restored(int version, mbedtls_ssl_session *out)
{
    struct auth_env e;
    int rc;
    mbedtls_ssl_session_init(out);
    if (env_init(&e, version) != 0) {
        return -1;
    }
    if (local_pair_handshake(e.pair) != 0 ||
        mbedtls_ssl_get_verify_result(&e.pair->client) != 0 ||
        local_pair_exchange(e.pair) != 0) {
        rc = -1;
    } else {
        rc = export_roundtrip(&e, out);
    }
    env_free(&e);
    return rc;
}

/* ------------------------------------------------------------------ */
/* Group: binding                                                      */
/* ------------------------------------------------------------------ */

static int binding_match_resume_impl(int version)
{
    struct auth_env e;
    mbedtls_ssl_session restored;
    unsigned calls_full, calls_resume;

    mbedtls_ssl_session_init(&restored);
    TASK_CHECK(env_init(&e, version) == 0);
    TASK_CHECK(do_full_labeled(&e, LABEL_A, LABEL_A_LEN) == 0);
    calls_full = e.world.verify_calls;
    TASK_CHECK(calls_full > 0);
    TASK_CHECK(export_roundtrip(&e, &restored) == 0);
    TASK_CHECK(binding_matches(&restored, LABEL_A, LABEL_A_LEN));

    /* Import first, label second: both orders must work. */
    TASK_CHECK(env_renew_pair(&e) == 0);
    TASK_CHECK(mbedtls_ssl_set_session(&e.pair->client, &restored) == 0);
    TASK_CHECK(mbedtls_ssl_set_authentication_context(
                  &e.pair->client, LABEL_A, LABEL_A_LEN) == 0);

    TASK_CHECK(local_pair_handshake(e.pair) == 0);
    TASK_CHECK(mbedtls_ssl_get_verify_result(&e.pair->client) == 0);
    TASK_CHECK(local_pair_exchange(e.pair) == 0);
    calls_resume = e.world.verify_calls;
    /* Real session-ID / ticket resumption skips certificate verification. */
    TASK_CHECK(calls_resume == calls_full);

    mbedtls_ssl_session_free(&restored);
    env_free(&e);
    return 0;
}

static int binding_match_tls12(void)
{
    return binding_match_resume_impl(MBEDTLS_SSL_VERSION_TLS1_2);
}

static int binding_match_tls13(void)
{
    return binding_match_resume_impl(MBEDTLS_SSL_VERSION_TLS1_3);
}

static int binding_mismatch_no_bytes_impl(int version)
{
    struct auth_env e;
    mbedtls_ssl_session restored;
    int r;

    mbedtls_ssl_session_init(&restored);
    TASK_CHECK(make_bound_restored(version, LABEL_A, LABEL_A_LEN,
                                   &restored) == 0);

    TASK_CHECK(env_init(&e, version) == 0);
    TASK_CHECK(mbedtls_ssl_set_session(&e.pair->client, &restored) == 0);
    TASK_CHECK(mbedtls_ssl_set_authentication_context(
                  &e.pair->client, LABEL_B, LABEL_B_LEN) == 0);

    r = local_pair_handshake(e.pair);
    TASK_CHECK(r == MBEDTLS_ERR_SSL_BAD_INPUT_DATA);
    /* The send callback must never have seen a ClientHello byte. */
    TASK_CHECK(e.pair->c2s.sent == 0);
    TASK_CHECK(e.pair->c2s.used == 0);
    /* Fresh world: the rejected attempt never reached certificate checks. */
    TASK_CHECK(e.world.verify_calls == 0);

    /* No automatic fallback to an unconstrained full handshake: repeating
     * the handshake on the same frozen context fails identically and still
     * sends nothing. */
    r = mbedtls_ssl_handshake(&e.pair->client);
    TASK_CHECK(r == MBEDTLS_ERR_SSL_BAD_INPUT_DATA);
    TASK_CHECK(e.pair->c2s.sent == 0);

    /* The server has no ClientHello to read. */
    r = mbedtls_ssl_handshake(&e.pair->server);
    TASK_CHECK(r == MBEDTLS_ERR_SSL_WANT_READ);
    TASK_CHECK(e.pair->s2c.used == 0);

    mbedtls_ssl_session_free(&restored);
    env_free(&e);
    return 0;
}

static int binding_mismatch_tls12(void)
{
    return binding_mismatch_no_bytes_impl(MBEDTLS_SSL_VERSION_TLS1_2);
}

static int binding_mismatch_tls13(void)
{
    return binding_mismatch_no_bytes_impl(MBEDTLS_SSL_VERSION_TLS1_3);
}

static int binding_bound_unbound_either_direction(void)
{
    int versions[2] = { MBEDTLS_SSL_VERSION_TLS1_2,
                        MBEDTLS_SSL_VERSION_TLS1_3 };
    size_t v;

    for (v = 0; v < sizeof(versions) / sizeof(versions[0]); v++) {
        int version = versions[v];
        mbedtls_ssl_session bound, unbound;
        struct auth_env e;

        mbedtls_ssl_session_init(&bound);
        mbedtls_ssl_session_init(&unbound);
        TASK_CHECK(make_bound_restored(version, LABEL_A, LABEL_A_LEN,
                                       &bound) == 0);
        TASK_CHECK(make_unbound_restored(version, &unbound) == 0);

        /* Bound candidate imported into an explicitly unbound connection. */
        TASK_CHECK(env_init(&e, version) == 0);
        TASK_CHECK(mbedtls_ssl_set_session(&e.pair->client, &bound) == 0);
        TASK_CHECK(mbedtls_ssl_set_authentication_context(
                      &e.pair->client, NULL, 0) == 0);
        TASK_CHECK(local_pair_handshake(e.pair) ==
                   MBEDTLS_ERR_SSL_BAD_INPUT_DATA);
        TASK_CHECK(e.pair->c2s.sent == 0);
        env_free(&e);

        /* Unbound candidate imported into a bound connection. */
        TASK_CHECK(env_init(&e, version) == 0);
        TASK_CHECK(mbedtls_ssl_set_session(&e.pair->client, &unbound) == 0);
        TASK_CHECK(mbedtls_ssl_set_authentication_context(
                      &e.pair->client, LABEL_A, LABEL_A_LEN) == 0);
        TASK_CHECK(local_pair_handshake(e.pair) ==
                   MBEDTLS_ERR_SSL_BAD_INPUT_DATA);
        TASK_CHECK(e.pair->c2s.sent == 0);
        env_free(&e);

        mbedtls_ssl_session_free(&bound);
        mbedtls_ssl_session_free(&unbound);
    }
    return 0;
}

static int binding_label_keeps_hostname_guard_tls13(void)
{
    struct auth_env e;
    mbedtls_ssl_session restored;
    int r;

    mbedtls_ssl_session_init(&restored);
    /* Build the bound ticket inside the same policy world that will serve
     * the resumed connections, so the ticket key/cache stay valid. */
    TASK_CHECK(env_init(&e, MBEDTLS_SSL_VERSION_TLS1_3) == 0);
    /* local_pair_init() sets hostname "fixture.local", matching the cert. */
    TASK_CHECK(do_full_labeled(&e, LABEL_A, LABEL_A_LEN) == 0);
    TASK_CHECK(export_roundtrip(&e, &restored) == 0);
    TASK_CHECK(restored.hostname != NULL);
    TASK_CHECK(strcmp(restored.hostname, "fixture.local") == 0);

    /* Fresh pair in the same world: resume with the SAME label but a
     * DIFFERENT expected hostname. The TLS 1.3 ticket/hostname guard must
     * fire even though the label matches. */
    TASK_CHECK(env_renew_pair(&e) == 0);
    TASK_CHECK(mbedtls_ssl_set_hostname(&e.pair->client,
                                       "other.example") == 0);
    TASK_CHECK(mbedtls_ssl_set_session(&e.pair->client, &restored) == 0);
    TASK_CHECK(mbedtls_ssl_set_authentication_context(
                  &e.pair->client, LABEL_A, LABEL_A_LEN) == 0);
    r = local_pair_handshake(e.pair);
    TASK_CHECK(r == MBEDTLS_ERR_SSL_BAD_INPUT_DATA);
    TASK_CHECK(e.pair->c2s.sent == 0);

    /* Reset (clears the frozen label too), restore the matching hostname and
     * rebind: genuine ticket resumption succeeds, proving the rejection was
     * the hostname guard rather than the label. */
    TASK_CHECK(local_pair_reset(e.pair) == 0);
    TASK_CHECK(mbedtls_ssl_set_hostname(&e.pair->client,
                                       "fixture.local") == 0);
    TASK_CHECK(mbedtls_ssl_set_session(&e.pair->client, &restored) == 0);
    TASK_CHECK(mbedtls_ssl_set_authentication_context(
                  &e.pair->client, LABEL_A, LABEL_A_LEN) == 0);
    TASK_CHECK(local_pair_handshake(e.pair) == 0);
    TASK_CHECK(local_pair_exchange(e.pair) == 0);

    mbedtls_ssl_session_free(&restored);
    env_free(&e);
    return 0;
}

/* ------------------------------------------------------------------ */
/* Group: persistence                                                  */
/* ------------------------------------------------------------------ */

static int persistence_save_load_impl(int version)
{
    static const unsigned char label[6] = {
        0x00, 0x01, 0x7F, 0x80, 0xFF, 0x10
    };
    struct auth_env e;
    mbedtls_ssl_session sess, loaded;
    unsigned char *buf = NULL;
    size_t n = 0, out_len = 0;
    unsigned calls_before_resume;

    mbedtls_ssl_session_init(&sess);
    mbedtls_ssl_session_init(&loaded);
    TASK_CHECK(env_init(&e, version) == 0);
    TASK_CHECK(do_full_labeled(&e, label, sizeof(label)) == 0);
    calls_before_resume = e.world.verify_calls;
    TASK_CHECK(calls_before_resume > 0);
    TASK_CHECK(mbedtls_ssl_get_session(&e.pair->client, &sess) == 0);

    /* Size probe: NULL buffer / zero length reports the required size. */
    TASK_CHECK(mbedtls_ssl_session_save(&sess, NULL, 0, &n) ==
               MBEDTLS_ERR_SSL_BUFFER_TOO_SMALL);
    TASK_CHECK(n > 0);
    buf = malloc(n);
    TASK_CHECK(buf != NULL);

    out_len = n;
    TASK_CHECK(mbedtls_ssl_session_save(&sess, buf, out_len, &out_len) == 0);
    TASK_CHECK(out_len == n);

    /* A one-byte-short buffer is reported as too small, not truncated. */
    TASK_CHECK(mbedtls_ssl_session_save(&sess, buf, n - 1, &out_len) ==
               MBEDTLS_ERR_SSL_BUFFER_TOO_SMALL);

    TASK_CHECK(mbedtls_ssl_session_load(&loaded, buf, n) == 0);
    TASK_CHECK(binding_matches(&loaded, label, sizeof(label)));
    TASK_CHECK(loaded.tls_version == sess.tls_version);

    /* The loaded binding is usable for a real same-label resumption. */
    TASK_CHECK(env_renew_pair(&e) == 0);
    TASK_CHECK(mbedtls_ssl_set_session(&e.pair->client, &loaded) == 0);
    TASK_CHECK(mbedtls_ssl_set_authentication_context(
                  &e.pair->client, label, sizeof(label)) == 0);
    TASK_CHECK(local_pair_handshake(e.pair) == 0);
    TASK_CHECK(local_pair_exchange(e.pair) == 0);
    TASK_CHECK(e.world.verify_calls == calls_before_resume);

    free(buf);
    mbedtls_ssl_session_free(&sess);
    mbedtls_ssl_session_free(&loaded);
    env_free(&e);
    return 0;
}

static int persistence_save_load_tls12(void)
{
    return persistence_save_load_impl(MBEDTLS_SSL_VERSION_TLS1_2);
}

static int persistence_save_load_tls13(void)
{
    return persistence_save_load_impl(MBEDTLS_SSL_VERSION_TLS1_3);
}

static int persistence_session_copy_ownership(void)
{
    int versions[2] = { MBEDTLS_SSL_VERSION_TLS1_2,
                        MBEDTLS_SSL_VERSION_TLS1_3 };
    size_t v;

    for (v = 0; v < sizeof(versions) / sizeof(versions[0]); v++) {
        int version = versions[v];
        struct auth_env e;
        mbedtls_ssl_session src, dst, reloaded;
        unsigned char *buf = NULL;
        size_t n = 0, out_len = 0;
        unsigned calls;

        mbedtls_ssl_session_init(&src);
        mbedtls_ssl_session_init(&dst);
        mbedtls_ssl_session_init(&reloaded);
        TASK_CHECK(env_init(&e, version) == 0);
        TASK_CHECK(do_full_labeled(&e, LABEL_A, LABEL_A_LEN) == 0);
        TASK_CHECK(mbedtls_ssl_get_session(&e.pair->client, &src) == 0);

        /* The internal copy path used by get_session/set_session. */
        TASK_CHECK(mbedtls_ssl_session_copy(&dst, &src) == 0);
        TASK_CHECK(binding_matches(&dst, LABEL_A, LABEL_A_LEN));

        /* Free the source: the copy owns its deep-copied heap members and
         * the inline binding must survive. */
        mbedtls_ssl_session_free(&src);
        TASK_CHECK(binding_matches(&dst, LABEL_A, LABEL_A_LEN));

        TASK_CHECK(mbedtls_ssl_session_save(&dst, NULL, 0, &n) ==
                   MBEDTLS_ERR_SSL_BUFFER_TOO_SMALL);
        TASK_CHECK(n > 0);
        buf = malloc(n);
        TASK_CHECK(buf != NULL);
        out_len = n;
        TASK_CHECK(mbedtls_ssl_session_save(&dst, buf, out_len,
                                            &out_len) == 0);
        TASK_CHECK(mbedtls_ssl_session_load(&reloaded, buf, out_len) == 0);
        TASK_CHECK(binding_matches(&reloaded, LABEL_A, LABEL_A_LEN));
        free(buf);
        buf = NULL;

        /* The copied session itself drives a successful resumption. */
        TASK_CHECK(env_renew_pair(&e) == 0);
        TASK_CHECK(mbedtls_ssl_set_session(&e.pair->client, &dst) == 0);
        TASK_CHECK(mbedtls_ssl_set_authentication_context(
                      &e.pair->client, LABEL_A, LABEL_A_LEN) == 0);
        calls = e.world.verify_calls;
        TASK_CHECK(local_pair_handshake(e.pair) == 0);
        TASK_CHECK(local_pair_exchange(e.pair) == 0);
        TASK_CHECK(e.world.verify_calls == calls);

        mbedtls_ssl_session_free(&dst);
        mbedtls_ssl_session_free(&reloaded);
        env_free(&e);
    }
    return 0;
}

static int persistence_truncation_and_bad_binding(void)
{
    static const unsigned char label[4] = { 0xDE, 0xAD, 0xBE, 0xEF };
    static const size_t cuts[] = {
        0, 1, 4, 5, 8, 9, 10, 11, 12, 16, 32, 64
    };
    struct auth_env e;
    mbedtls_ssl_session sess, bad;
    unsigned char *blob = NULL, *evil = NULL;
    size_t n = 0, i;
    int r;

    mbedtls_ssl_session_init(&sess);
    mbedtls_ssl_session_init(&bad);
    TASK_CHECK(env_init(&e, MBEDTLS_SSL_VERSION_TLS1_2) == 0);
    TASK_CHECK(do_full_labeled(&e, label, sizeof(label)) == 0);
    TASK_CHECK(mbedtls_ssl_get_session(&e.pair->client, &sess) == 0);
    TASK_CHECK(mbedtls_ssl_session_save(&sess, NULL, 0, &n) ==
               MBEDTLS_ERR_SSL_BUFFER_TOO_SMALL);
    TASK_CHECK(n > 0);
    blob = malloc(n);
    TASK_CHECK(blob != NULL);
    TASK_CHECK(mbedtls_ssl_session_save(&sess, blob, n, &n) == 0);
    /* Binding length byte lives right after the 5-byte header and the
     * 4-byte version/endpoint/ciphersuite common header: offset 9. */
    TASK_CHECK(n > 12 && blob[9] == sizeof(label));

    /* Every truncation must error; the failed public load cleans the object
     * and the same session structure can load the complete blob afterwards. */
    for (i = 0; i < sizeof(cuts) / sizeof(cuts[0]); i++) {
        size_t cut = cuts[i] < n ? cuts[i] : n;
        mbedtls_ssl_session_init(&bad);
        r = mbedtls_ssl_session_load(&bad, blob, cut);
        TASK_CHECK(r != 0);
        r = mbedtls_ssl_session_load(&bad, blob, n);
        TASK_CHECK(r == 0);
        TASK_CHECK(binding_matches(&bad, label, sizeof(label)));
        mbedtls_ssl_session_free(&bad);
    }

    /* Impossible binding length (> 32) is rejected, not clamped to unbound. */
    evil = malloc(n);
    TASK_CHECK(evil != NULL);
    memcpy(evil, blob, n);
    evil[9] = 33;
    mbedtls_ssl_session_init(&bad);
    TASK_CHECK(mbedtls_ssl_session_load(&bad, evil, n) ==
               MBEDTLS_ERR_SSL_BAD_INPUT_DATA);
    TASK_CHECK(mbedtls_ssl_session_load(&bad, blob, n) == 0);
    TASK_CHECK(binding_matches(&bad, label, sizeof(label)));
    mbedtls_ssl_session_free(&bad);

    /* Incomplete binding: length claims 10 bytes but only 2 remain. */
    memcpy(evil, blob, n);
    evil[9] = 10;
    mbedtls_ssl_session_init(&bad);
    TASK_CHECK(mbedtls_ssl_session_load(&bad, evil, 12) ==
               MBEDTLS_ERR_SSL_BAD_INPUT_DATA);
    mbedtls_ssl_session_free(&bad);

    /* A blob with a stale/unknown serialization header is a version
     * mismatch and never decodes as an unbound session. */
    {
        unsigned char legacy[64];
        memset(legacy, 0, sizeof(legacy));
        legacy[0] = MBEDTLS_VERSION_MAJOR;
        legacy[1] = MBEDTLS_VERSION_MINOR;
        legacy[2] = MBEDTLS_VERSION_PATCH;
        legacy[3] = 0x00;
        legacy[4] = 0x00;
        mbedtls_ssl_session_init(&bad);
        TASK_CHECK(mbedtls_ssl_session_load(&bad, legacy, sizeof(legacy)) ==
                   MBEDTLS_ERR_SSL_VERSION_MISMATCH);
        TASK_CHECK(mbedtls_ssl_session_load(&bad, blob, n) == 0);
        TASK_CHECK(binding_matches(&bad, label, sizeof(label)));
        mbedtls_ssl_session_free(&bad);
    }

    free(evil);
    free(blob);
    mbedtls_ssl_session_free(&sess);
    env_free(&e);
    return 0;
}

/* ------------------------------------------------------------------ */
/* Group: lifecycle                                                   */
/* ------------------------------------------------------------------ */

static int lifecycle_setter_validation(void)
{
    struct local_world w;
    struct local_pair *p = calloc(1, sizeof(*p));
    mbedtls_ssl_context bare;
    unsigned char one_zero[1] = { 0x00 };
    unsigned char long32[MBEDTLS_SSL_AUTH_CONTEXT_MAX_LEN];
    unsigned char mutable[3] = { 0x41, 0x00, 0x47 };
    size_t i;

    TASK_CHECK(p != NULL);
    mbedtls_ssl_init(&bare);

    /* NULL context. */
    TASK_CHECK(mbedtls_ssl_set_authentication_context(NULL, LABEL_A,
                                                       LABEL_A_LEN) ==
               MBEDTLS_ERR_SSL_BAD_INPUT_DATA);
    /* Unconfigured context, both labeled and explicit-unbound calls. */
    TASK_CHECK(mbedtls_ssl_set_authentication_context(&bare, LABEL_A,
                                                    LABEL_A_LEN) ==
               MBEDTLS_ERR_SSL_BAD_INPUT_DATA);
    TASK_CHECK(mbedtls_ssl_set_authentication_context(&bare, NULL, 0) ==
               MBEDTLS_ERR_SSL_BAD_INPUT_DATA);

    TASK_CHECK(local_world_init(&w, MBEDTLS_SSL_VERSION_TLS1_2) == 0);
    TASK_CHECK(local_pair_init(&w, p) == 0);

    /* Server contexts are rejected. */
    TASK_CHECK(mbedtls_ssl_set_authentication_context(&p->server, LABEL_A,
                                                     LABEL_A_LEN) ==
               MBEDTLS_ERR_SSL_BAD_INPUT_DATA);
    TASK_CHECK(mbedtls_ssl_set_authentication_context(&p->server, NULL, 0) ==
               MBEDTLS_ERR_SSL_BAD_INPUT_DATA);

    /* Argument matrix; each failure leaves the state unchanged. */
    TASK_CHECK(mbedtls_ssl_set_authentication_context(&p->client, NULL, 1) ==
               MBEDTLS_ERR_SSL_BAD_INPUT_DATA);
    TASK_CHECK(mbedtls_ssl_set_authentication_context(&p->client, LABEL_A, 0) ==
               MBEDTLS_ERR_SSL_BAD_INPUT_DATA);
    TASK_CHECK(mbedtls_ssl_set_authentication_context(&p->client, LABEL_A,
                                                     33) ==
               MBEDTLS_ERR_SSL_BAD_INPUT_DATA);
    TASK_CHECK(mbedtls_ssl_set_authentication_context(&p->client, LABEL_A,
                                                     1000) ==
               MBEDTLS_ERR_SSL_BAD_INPUT_DATA);
    TASK_CHECK(p->client.auth_context_len == 0);
    TASK_CHECK(p->client.auth_context_locked == 0);

    /* Length 1 with a zero byte is accepted and copied exactly. */
    TASK_CHECK(mbedtls_ssl_set_authentication_context(&p->client,
                                                     one_zero, 1) == 0);
    TASK_CHECK(p->client.auth_context_len == 1);
    TASK_CHECK(p->client.auth_context[0] == 0x00);

    /* Maximum length 32, all bytes distinct. */
    for (i = 0; i < sizeof(long32); i++) {
        long32[i] = (unsigned char) (i + 1);
    }
    TASK_CHECK(mbedtls_ssl_set_authentication_context(
                  &p->client, long32, sizeof(long32)) == 0);
    TASK_CHECK(p->client.auth_context_len ==
               MBEDTLS_SSL_AUTH_CONTEXT_MAX_LEN);
    TASK_CHECK(memcmp(p->client.auth_context, long32, sizeof(long32)) == 0);

    /* Caller buffer may be mutated immediately; the copy is independent. */
    TASK_CHECK(mbedtls_ssl_set_authentication_context(
                  &p->client, mutable, sizeof(mutable)) == 0);
    mutable[0] = 0x42;
    mutable[1] = 0xFF;
    mutable[2] = 0x00;
    TASK_CHECK(p->client.auth_context_len == LABEL_A_LEN);
    TASK_CHECK(p->client.auth_context[0] == 0x41);
    TASK_CHECK(p->client.auth_context[1] == 0x00);
    TASK_CHECK(p->client.auth_context[2] == 0x47);

    /* An invalid call between valid operations does not replace the label. */
    TASK_CHECK(mbedtls_ssl_set_authentication_context(&p->client, LABEL_B,
                                                     99) ==
               MBEDTLS_ERR_SSL_BAD_INPUT_DATA);
    TASK_CHECK(memcmp(p->client.auth_context, LABEL_A, LABEL_A_LEN) == 0);

    /* Repeated valid calls replace the current label. */
    TASK_CHECK(mbedtls_ssl_set_authentication_context(
                  &p->client, LABEL_B, LABEL_B_LEN) == 0);
    TASK_CHECK(memcmp(p->client.auth_context, LABEL_B, LABEL_B_LEN) == 0);

    /* NULL/0 returns to explicit legacy unbound mode. */
    TASK_CHECK(mbedtls_ssl_set_authentication_context(&p->client, NULL, 0) ==
               0);
    TASK_CHECK(p->client.auth_context_len == 0);
    TASK_CHECK(p->client.auth_context_locked == 0);

    local_pair_free(p);
    free(p);
    local_world_free(&w);
    return 0;
}

static int lifecycle_both_orders_impl(int version)
{
    struct auth_env e;
    mbedtls_ssl_session restored;

    mbedtls_ssl_session_init(&restored);
    /* Create the bound candidate inside this world so both follow-up
     * connections resume against the same cache/ticket context. */
    TASK_CHECK(env_init(&e, version) == 0);
    TASK_CHECK(do_full_labeled(&e, LABEL_A, LABEL_A_LEN) == 0);
    TASK_CHECK(export_roundtrip(&e, &restored) == 0);
    TASK_CHECK(binding_matches(&restored, LABEL_A, LABEL_A_LEN));

    /* Order 1: label before importing the candidate. */
    TASK_CHECK(env_renew_pair(&e) == 0);
    TASK_CHECK(mbedtls_ssl_set_authentication_context(
                  &e.pair->client, LABEL_A, LABEL_A_LEN) == 0);
    TASK_CHECK(mbedtls_ssl_set_session(&e.pair->client, &restored) == 0);
    TASK_CHECK(local_pair_handshake(e.pair) == 0);
    TASK_CHECK(local_pair_exchange(e.pair) == 0);

    /* Order 2: import before setting the label, on another fresh pair. */
    TASK_CHECK(env_renew_pair(&e) == 0);
    TASK_CHECK(mbedtls_ssl_set_session(&e.pair->client, &restored) == 0);
    TASK_CHECK(mbedtls_ssl_set_authentication_context(
                  &e.pair->client, LABEL_A, LABEL_A_LEN) == 0);
    TASK_CHECK(local_pair_handshake(e.pair) == 0);
    TASK_CHECK(local_pair_exchange(e.pair) == 0);

    mbedtls_ssl_session_free(&restored);
    env_free(&e);
    return 0;
}

static int lifecycle_both_orders(void)
{
    TASK_CHECK(lifecycle_both_orders_impl(MBEDTLS_SSL_VERSION_TLS1_2) == 0);
    TASK_CHECK(lifecycle_both_orders_impl(MBEDTLS_SSL_VERSION_TLS1_3) == 0);
    return 0;
}

static int lifecycle_freeze_impl(int version)
{
    struct auth_env e;
    int r;

    TASK_CHECK(env_init(&e, version) == 0);
    TASK_CHECK(mbedtls_ssl_set_authentication_context(
                  &e.pair->client, LABEL_A, LABEL_A_LEN) == 0);

    /* Drive the client alone until it waits for the server. The ClientHello
     * has by then been processed and handed to the send callback. */
    r = mbedtls_ssl_handshake(&e.pair->client);
    TASK_CHECK(r == MBEDTLS_ERR_SSL_WANT_READ ||
               r == MBEDTLS_ERR_SSL_WANT_WRITE);
    TASK_CHECK(e.pair->c2s.sent > 0);
    TASK_CHECK(e.pair->client.auth_context_locked == 1);

    /* The label is frozen: replacement and clearing are rejected and the
     * frozen bytes are unchanged. */
    TASK_CHECK(mbedtls_ssl_set_authentication_context(
                  &e.pair->client, LABEL_B, LABEL_B_LEN) ==
               MBEDTLS_ERR_SSL_BAD_INPUT_DATA);
    TASK_CHECK(mbedtls_ssl_set_authentication_context(
                  &e.pair->client, NULL, 0) ==
               MBEDTLS_ERR_SSL_BAD_INPUT_DATA);
    TASK_CHECK(memcmp(e.pair->client.auth_context, LABEL_A,
                      LABEL_A_LEN) == 0);

    /* Finish the attempt with the frozen label through the normal driver. */
    TASK_CHECK(local_pair_handshake(e.pair) == 0);
    TASK_CHECK(local_pair_exchange(e.pair) == 0);

    /* Post-completion mutation is rejected too. */
    TASK_CHECK(mbedtls_ssl_set_authentication_context(
                  &e.pair->client, LABEL_B, LABEL_B_LEN) ==
               MBEDTLS_ERR_SSL_BAD_INPUT_DATA);

    env_free(&e);
    return 0;
}

static int lifecycle_freeze_across_attempt(void)
{
    TASK_CHECK(lifecycle_freeze_impl(MBEDTLS_SSL_VERSION_TLS1_2) == 0);
    TASK_CHECK(lifecycle_freeze_impl(MBEDTLS_SSL_VERSION_TLS1_3) == 0);
    return 0;
}

static int lifecycle_reset_unbind_rebind_impl(int version)
{
    struct auth_env e;
    mbedtls_ssl_session restored;
    unsigned calls;

    mbedtls_ssl_session_init(&restored);
    TASK_CHECK(env_init(&e, version) == 0);
    TASK_CHECK(do_full_labeled(&e, LABEL_A, LABEL_A_LEN) == 0);
    calls = e.world.verify_calls;
    TASK_CHECK(export_roundtrip(&e, &restored) == 0);
    TASK_CHECK(binding_matches(&restored, LABEL_A, LABEL_A_LEN));

    /* Same-label resumption works. */
    TASK_CHECK(env_renew_pair(&e) == 0);
    TASK_CHECK(mbedtls_ssl_set_session(&e.pair->client, &restored) == 0);
    TASK_CHECK(mbedtls_ssl_set_authentication_context(
                  &e.pair->client, LABEL_A, LABEL_A_LEN) == 0);
    TASK_CHECK(local_pair_handshake(e.pair) == 0);
    TASK_CHECK(local_pair_exchange(e.pair) == 0);
    TASK_CHECK(e.world.verify_calls == calls);

    /* Reset clears the connection label and lock; the exported candidate is
     * independent and keeps its binding. */
    TASK_CHECK(local_pair_reset(e.pair) == 0);
    TASK_CHECK(e.pair->client.auth_context_len == 0);
    TASK_CHECK(e.pair->client.auth_context_locked == 0);
    TASK_CHECK(binding_matches(&restored, LABEL_A, LABEL_A_LEN));

    /* An unbound connection cannot use a bound candidate. */
    TASK_CHECK(mbedtls_ssl_set_session(&e.pair->client, &restored) == 0);
    TASK_CHECK(local_pair_handshake(e.pair) ==
               MBEDTLS_ERR_SSL_BAD_INPUT_DATA);
    TASK_CHECK(e.pair->c2s.sent == 0);

    /* Reset again, re-import and rebind to the original policy label: the
     * stored credential becomes usable again. */
    TASK_CHECK(local_pair_reset(e.pair) == 0);
    TASK_CHECK(mbedtls_ssl_set_session(&e.pair->client, &restored) == 0);
    TASK_CHECK(mbedtls_ssl_set_authentication_context(
                  &e.pair->client, LABEL_A, LABEL_A_LEN) == 0);
    calls = e.world.verify_calls;
    TASK_CHECK(local_pair_handshake(e.pair) == 0);
    TASK_CHECK(local_pair_exchange(e.pair) == 0);
    TASK_CHECK(e.world.verify_calls == calls);

    mbedtls_ssl_session_free(&restored);
    env_free(&e);
    return 0;
}

static int lifecycle_reset_unbind_rebind(void)
{
    TASK_CHECK(lifecycle_reset_unbind_rebind_impl(
                   MBEDTLS_SSL_VERSION_TLS1_2) == 0);
    TASK_CHECK(lifecycle_reset_unbind_rebind_impl(
                   MBEDTLS_SSL_VERSION_TLS1_3) == 0);
    return 0;
}

static int lifecycle_unbound_legacy_resume_impl(int version)
{
    struct auth_env e;
    mbedtls_ssl_session restored;
    unsigned calls;

    mbedtls_ssl_session_init(&restored);
    TASK_CHECK(env_init(&e, version) == 0);
    /* No setter call: the legacy opt-out path must behave exactly as before. */
    TASK_CHECK(local_pair_handshake(e.pair) == 0);
    TASK_CHECK(mbedtls_ssl_get_verify_result(&e.pair->client) == 0);
    TASK_CHECK(local_pair_exchange(e.pair) == 0);
    calls = e.world.verify_calls;
    TASK_CHECK(calls > 0);
    TASK_CHECK(export_roundtrip(&e, &restored) == 0);
    TASK_CHECK(restored.auth_context_len == 0);

    TASK_CHECK(env_renew_pair(&e) == 0);
    TASK_CHECK(mbedtls_ssl_set_session(&e.pair->client, &restored) == 0);
    /* Explicit unbound selection is equivalent to never enabling the feature. */
    TASK_CHECK(mbedtls_ssl_set_authentication_context(
                  &e.pair->client, NULL, 0) == 0);
    TASK_CHECK(local_pair_handshake(e.pair) == 0);
    TASK_CHECK(local_pair_exchange(e.pair) == 0);
    TASK_CHECK(e.world.verify_calls == calls);

    mbedtls_ssl_session_free(&restored);
    env_free(&e);
    return 0;
}

static int lifecycle_unbound_legacy_resume(void)
{
    TASK_CHECK(lifecycle_unbound_legacy_resume_impl(
                   MBEDTLS_SSL_VERSION_TLS1_2) == 0);
    TASK_CHECK(lifecycle_unbound_legacy_resume_impl(
                   MBEDTLS_SSL_VERSION_TLS1_3) == 0);
    return 0;
}

/* ------------------------------------------------------------------ */
/* Case registration consumed by task_support/driver.c                  */
/* ------------------------------------------------------------------ */

const struct task_case task_cases[] = {
    /* binding */
    { "binding", "match_tls12_session_id",       binding_match_tls12 },
    { "binding", "match_tls13_ticket",          binding_match_tls13 },
    { "binding", "mismatch_rejected_tls12",     binding_mismatch_tls12 },
    { "binding", "mismatch_rejected_tls13",     binding_mismatch_tls13 },
    { "binding", "bound_unbound_both_directions",
      binding_bound_unbound_either_direction },
    { "binding", "matching_label_keeps_hostname_guard_tls13",
      binding_label_keeps_hostname_guard_tls13 },
    /* persistence */
    { "persistence", "save_load_binding_tls12",
      persistence_save_load_tls12 },
    { "persistence", "save_load_binding_tls13",
      persistence_save_load_tls13 },
    { "persistence", "session_copy_ownership",
      persistence_session_copy_ownership },
    { "persistence", "truncation_and_bad_binding",
      persistence_truncation_and_bad_binding },
    /* lifecycle */
    { "lifecycle", "setter_validation_raw_copy",
      lifecycle_setter_validation },
    { "lifecycle", "both_setter_import_orders",
      lifecycle_both_orders },
    { "lifecycle", "freeze_after_start_and_completion",
      lifecycle_freeze_across_attempt },
    { "lifecycle", "reset_unbind_rebind",
      lifecycle_reset_unbind_rebind },
    { "lifecycle", "unbound_legacy_resume",
      lifecycle_unbound_legacy_resume },
};

const size_t task_case_count =
    sizeof(task_cases) / sizeof(task_cases[0]);
