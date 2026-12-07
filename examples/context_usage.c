/*
 * context_usage.c - minimal consumer of
 * mbedtls_ssl_set_authentication_context().
 *
 * Uses the in-memory local TLS fixture (generated certificate, fragmented
 * memory transports, no sockets or key files) to show:
 *   1. a full handshake under an application policy label;
 *   2. exporting the session, save/load round-trip and resuming it on a
 *      fresh connection with the SAME label (real session ID for TLS 1.2,
 *      post-handshake ticket for TLS 1.3);
 *   3. that resumption performs no new certificate verification callbacks.
 *
 * Prints CONTEXT_USAGE_COMPLETE only after every check has succeeded.
 */
#include "local_tls.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(cond) do { \
    if (!(cond)) { \
        fprintf(stderr, "context_usage FAIL %s:%d: %s\n", \
                __FILE__, __LINE__, #cond); \
        return 1; \
    } \
} while (0)

/* A label with an embedded NUL and a high byte: raw bytes, length counted. */
static const unsigned char CONTEXT_LABEL[] = {
    'a', 'u', 't', 'h', 0x00, 'c', 't', 'x', 0xFF
};
#define CONTEXT_LABEL_LEN (sizeof(CONTEXT_LABEL))

static int run_version(int version, const char *name)
{
    struct local_world world;
    struct local_pair *pair = calloc(1, sizeof(*pair));
    mbedtls_ssl_session exported, restored;
    unsigned verify_before_resume;

    CHECK(pair != NULL);
    mbedtls_ssl_session_init(&exported);
    mbedtls_ssl_session_init(&restored);

    CHECK(local_world_init(&world, version) == 0);
    CHECK(local_pair_init(&world, pair) == 0);

    /* Label first, before the first handshake attempt. The library copies
     * the bytes; mutating CONTEXT_LABEL later would not affect the context. */
    CHECK(mbedtls_ssl_set_authentication_context(
              &pair->client, CONTEXT_LABEL, CONTEXT_LABEL_LEN) == 0);

    CHECK(local_pair_handshake(pair) == 0);
    CHECK(mbedtls_ssl_get_verify_result(&pair->client) == 0);
    CHECK(local_pair_exchange(pair) == 0);
    verify_before_resume = world.verify_calls;
    CHECK(verify_before_resume > 0);

    /* Export the bound session and persist it through save/load. */
    CHECK(mbedtls_ssl_get_session(&pair->client, &exported) == 0);
    CHECK(local_roundtrip(&exported, &restored) == 0);

    /* Fresh connection on the same shared policy world. Import the candidate
     * first and set the matching label afterwards: both orders are valid. */
    local_pair_free(pair);
    CHECK(local_pair_init(&world, pair) == 0);
    CHECK(mbedtls_ssl_set_session(&pair->client, &restored) == 0);
    CHECK(mbedtls_ssl_set_authentication_context(
              &pair->client, CONTEXT_LABEL, CONTEXT_LABEL_LEN) == 0);

    CHECK(local_pair_handshake(pair) == 0);
    CHECK(mbedtls_ssl_get_verify_result(&pair->client) == 0);
    CHECK(local_pair_exchange(pair) == 0);

    /* A genuine resumption (session ID or ticket) must not re-run the
     * certificate verification callback. */
    CHECK(world.verify_calls == verify_before_resume);

    printf("context_usage %s full=ok same_label_resume=ok "
           "verify_delta=0 label_len=%zu data=ok\n",
           name, CONTEXT_LABEL_LEN);

    local_pair_free(pair);
    free(pair);
    mbedtls_ssl_session_free(&exported);
    mbedtls_ssl_session_free(&restored);
    local_world_free(&world);
    return 0;
}

int main(void)
{
    CHECK(run_version(MBEDTLS_SSL_VERSION_TLS1_2, "TLS1.2") == 0);
    CHECK(run_version(MBEDTLS_SSL_VERSION_TLS1_3, "TLS1.3") == 0);

    puts("CONTEXT_USAGE_COMPLETE");
    return 0;
}
