#include "local_tls.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
/* The target harness (task_support/run.sh) compiles this consumer with
 * -DA4447_TARGET; the scenario below is gated on CHECK_TARGET. Map the
 * harness task flag onto the consumer gate so the new API is exercised. */
#if defined(A4447_TARGET) && !defined(CHECK_TARGET)
#define CHECK_TARGET 1
#endif
#define MUST(x) do { if (!(x)) { fprintf(stderr,"FAIL line=%d expression=%s\n",__LINE__,#x); return 1; } } while (0)
static int run(int version, const char *name)
{
    struct local_world w;
    struct local_pair *p = calloc(1, sizeof(*p));
    mbedtls_ssl_session session, restored;
    unsigned initial;
    MUST(p != NULL);
    mbedtls_ssl_session_init(&session); mbedtls_ssl_session_init(&restored);
    MUST(local_world_init(&w, version) == 0);
    MUST(local_pair_init(&w, p) == 0);
#ifdef CHECK_TARGET
    unsigned char policy[] = {0x41, 0, 0x47};
    MUST(mbedtls_ssl_set_authentication_context(&p->client, policy, sizeof(policy)) == 0);
    policy[0] = 0x42; /* Caller storage is no longer the connection identity. */
#endif
    MUST(local_pair_handshake(p) == 0);
    MUST(mbedtls_ssl_get_verify_result(&p->client) == 0);
    MUST(local_pair_exchange(p) == 0);
    initial = w.verify_calls; MUST(initial > 0);
    MUST(mbedtls_ssl_get_session(&p->client, &session) == 0);
    MUST(local_roundtrip(&session, &restored) == 0);
    local_pair_free(p); MUST(local_pair_init(&w, p) == 0);
    MUST(mbedtls_ssl_set_session(&p->client, &restored) == 0);
#ifdef CHECK_TARGET
    const unsigned char same[] = {0x41, 0, 0x47};
    MUST(mbedtls_ssl_set_authentication_context(&p->client, same, sizeof(same)) == 0);
#endif
    MUST(local_pair_handshake(p) == 0); MUST(local_pair_exchange(p) == 0);
    MUST(w.verify_calls == initial); /* Full handshakes cannot satisfy this. */
    printf("%s roundtrip=ok resumed=1 verify_delta=0 data=ok\n", name);
    local_pair_free(p); MUST(local_pair_init(&w, p) == 0);
    w.reject_cert = 1; /* New application policy rejects the same certificate. */
    MUST(mbedtls_ssl_set_session(&p->client, &restored) == 0);
#ifdef CHECK_TARGET
    const unsigned char other[] = {0x42, 0, 0x47};
    MUST(mbedtls_ssl_set_authentication_context(&p->client, other, sizeof(other)) == 0);
    MUST(local_pair_handshake(p) == MBEDTLS_ERR_SSL_BAD_INPUT_DATA);
    MUST(p->c2s.sent == 0); MUST(w.verify_calls == initial);
    printf("%s changed_policy=rejected client_bytes=0\n", name);
#else
    MUST(local_pair_handshake(p) == 0); MUST(local_pair_exchange(p) == 0);
    MUST(w.verify_calls == initial);
    printf("%s existing_policy_change=resumed verify_delta=0\n", name);
#endif
    /* A genuinely fresh handshake still obeys the certificate callback. */
    local_pair_free(p); MUST(local_pair_init(&w, p) == 0);
    MUST(local_pair_handshake(p) != 0); MUST(w.verify_calls > initial);
    w.reject_cert = 0;
    local_pair_free(p); MUST(local_pair_init(&w, p) == 0);
#ifdef CHECK_TARGET
    MUST(mbedtls_ssl_set_authentication_context(&p->client, other, sizeof(other)) == 0);
    MUST(local_pair_handshake(p) == 0); MUST(local_pair_exchange(p) == 0);
    MUST(local_pair_reset(p) == 0);
    MUST(mbedtls_ssl_set_session(&p->client, &restored) == 0);
    MUST(local_pair_handshake(p) == MBEDTLS_ERR_SSL_BAD_INPUT_DATA);
    MUST(p->c2s.sent == 0);
    MUST(local_pair_reset(p) == 0);
    MUST(mbedtls_ssl_set_session(&p->client, &restored) == 0);
    MUST(mbedtls_ssl_set_authentication_context(&p->client, same, sizeof(same)) == 0);
    initial = w.verify_calls;
    MUST(local_pair_handshake(p) == 0); MUST(local_pair_exchange(p) == 0);
    MUST(w.verify_calls == initial);
    printf("%s reset=unbound rebind=resumed\n", name);
#endif
    local_pair_free(p); free(p);
    mbedtls_ssl_session_free(&session); mbedtls_ssl_session_free(&restored);
    local_world_free(&w); return 0;
}
int main(int argc, char **argv)
{
    char line[64]; unsigned seen = 0;
    if (argc != 2) return 2;
    FILE *in = fopen(argv[1], "r"); if (!in) return 2;
    while (fgets(line, sizeof(line), in)) {
        if (!strcmp(line, "TLS1.2\n")) { if (run(MBEDTLS_SSL_VERSION_TLS1_2,"TLS1.2")) return 1; seen |= 1; }
        else if (!strcmp(line, "TLS1.3\n")) { if (run(MBEDTLS_SSL_VERSION_TLS1_3,"TLS1.3")) return 1; seen |= 2; }
        else return 2;
    }
    if (ferror(in) || fclose(in) || seen != 3) return 2;
#ifdef CHECK_TARGET
    puts("POLICY_DEMO_COMPLETE versions=2");
#else
    puts("BASELINE_COMPLETE versions=2");
#endif
    return 0;
}
