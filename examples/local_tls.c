/* Local integration fixture: real TLS records, no sockets or persistent keys. */
#include "local_tls.h"
#include "mbedtls/ecp.h"
#include "mbedtls/x509.h"
#include "psa/crypto.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define TRY(x) do { int r_ = (x); if (r_ != 0) { \
    fprintf(stderr, "%s:%d %s = -0x%x\n", __FILE__, __LINE__, #x, -r_); return r_; } } while (0)
static int send_bytes(void *ctx, const unsigned char *src, size_t n)
{
    struct pipe_buffer *b = ctx;
    if (n > sizeof(b->data) - b->used) return MBEDTLS_ERR_SSL_WANT_WRITE;
    memcpy(b->data + b->used, src, n); b->used += n; b->sent += n;
    return (int)n;
}
static int recv_bytes(void *ctx, unsigned char *dst, size_t n)
{
    struct pipe_buffer *b = ctx;
    if (b->used == 0) return MBEDTLS_ERR_SSL_WANT_READ;
    if (n > b->used) n = b->used;
    /* Deliberately fragment reads to exercise nonblocking state transitions. */
    if (n > 127) n = 127;
    memcpy(dst, b->data, n); b->used -= n;
    memmove(b->data, b->data + n, b->used); return (int)n;
}
static int client_send(void *ctx, const unsigned char *s, size_t n)
{ return send_bytes(&((struct local_pair *)ctx)->c2s, s, n); }
static int client_recv(void *ctx, unsigned char *s, size_t n)
{ return recv_bytes(&((struct local_pair *)ctx)->s2c, s, n); }
static int server_send(void *ctx, const unsigned char *s, size_t n)
{ return send_bytes(&((struct local_pair *)ctx)->s2c, s, n); }
static int server_recv(void *ctx, unsigned char *s, size_t n)
{ return recv_bytes(&((struct local_pair *)ctx)->c2s, s, n); }
static int verify(void *ctx, mbedtls_x509_crt *cert, int depth, uint32_t *flags)
{
    struct local_world *w = ctx; (void)cert; (void)depth;
    w->verify_calls++;
    if (w->reject_cert) *flags |= MBEDTLS_X509_BADCERT_OTHER;
    return 0;
}
int local_world_init(struct local_world *w, int version)
{
    unsigned char der[4096]; int n;
    mbedtls_x509write_cert writer;
    mbedtls_mpi serial;
    memset(w, 0, sizeof(*w));
    mbedtls_entropy_init(&w->entropy); mbedtls_ctr_drbg_init(&w->rng);
    mbedtls_pk_init(&w->key); mbedtls_x509_crt_init(&w->cert);
    mbedtls_ssl_config_init(&w->server_conf); mbedtls_ssl_config_init(&w->client_conf);
    mbedtls_ssl_cache_init(&w->cache); mbedtls_ssl_ticket_init(&w->tickets);
    if (psa_crypto_init() != PSA_SUCCESS) return -1;
    TRY(mbedtls_ctr_drbg_seed(&w->rng, mbedtls_entropy_func, &w->entropy,
                             (const unsigned char *)"local-fixture", 13));
    TRY(mbedtls_pk_setup(&w->key, mbedtls_pk_info_from_type(MBEDTLS_PK_ECKEY)));
    TRY(mbedtls_ecp_gen_key(MBEDTLS_ECP_DP_SECP256R1, mbedtls_pk_ec(w->key),
                           mbedtls_ctr_drbg_random, &w->rng));
    mbedtls_x509write_crt_init(&writer); mbedtls_mpi_init(&serial);
    TRY(mbedtls_mpi_lset(&serial, 47));
    mbedtls_x509write_crt_set_version(&writer, MBEDTLS_X509_CRT_VERSION_3);
    mbedtls_x509write_crt_set_md_alg(&writer, MBEDTLS_MD_SHA256);
    mbedtls_x509write_crt_set_subject_key(&writer, &w->key);
    mbedtls_x509write_crt_set_issuer_key(&writer, &w->key);
    TRY(mbedtls_x509write_crt_set_subject_name(&writer, "CN=fixture.local"));
    TRY(mbedtls_x509write_crt_set_issuer_name(&writer, "CN=fixture.local"));
    TRY(mbedtls_x509write_crt_set_serial(&writer, &serial));
    TRY(mbedtls_x509write_crt_set_validity(&writer, "20200101000000", "20400101000000"));
    TRY(mbedtls_x509write_crt_set_basic_constraints(&writer, 1, -1));
    TRY(mbedtls_x509write_crt_set_key_usage(&writer,
         MBEDTLS_X509_KU_DIGITAL_SIGNATURE | MBEDTLS_X509_KU_KEY_CERT_SIGN));
    n = mbedtls_x509write_crt_der(&writer, der, sizeof(der), mbedtls_ctr_drbg_random, &w->rng);
    if (n <= 0) return n ? n : -1;
    TRY(mbedtls_x509_crt_parse_der(&w->cert, der + sizeof(der) - n, (size_t)n));
    mbedtls_mpi_free(&serial); mbedtls_x509write_crt_free(&writer);
    TRY(mbedtls_ssl_config_defaults(&w->client_conf, MBEDTLS_SSL_IS_CLIENT,
                                   MBEDTLS_SSL_TRANSPORT_STREAM, MBEDTLS_SSL_PRESET_DEFAULT));
    TRY(mbedtls_ssl_config_defaults(&w->server_conf, MBEDTLS_SSL_IS_SERVER,
                                   MBEDTLS_SSL_TRANSPORT_STREAM, MBEDTLS_SSL_PRESET_DEFAULT));
    mbedtls_ssl_conf_min_tls_version(&w->client_conf, version);
    mbedtls_ssl_conf_max_tls_version(&w->client_conf, version);
    mbedtls_ssl_conf_min_tls_version(&w->server_conf, version);
    mbedtls_ssl_conf_max_tls_version(&w->server_conf, version);
    mbedtls_ssl_conf_rng(&w->client_conf, mbedtls_ctr_drbg_random, &w->rng);
    mbedtls_ssl_conf_rng(&w->server_conf, mbedtls_ctr_drbg_random, &w->rng);
    mbedtls_ssl_conf_authmode(&w->client_conf, MBEDTLS_SSL_VERIFY_REQUIRED);
    mbedtls_ssl_conf_ca_chain(&w->client_conf, &w->cert, NULL);
    mbedtls_ssl_conf_verify(&w->client_conf, verify, w);
    TRY(mbedtls_ssl_conf_own_cert(&w->server_conf, &w->cert, &w->key));
    mbedtls_ssl_conf_session_cache(&w->server_conf, &w->cache,
                                 mbedtls_ssl_cache_get, mbedtls_ssl_cache_set);
    if (version == MBEDTLS_SSL_VERSION_TLS1_2) {
        mbedtls_ssl_conf_session_tickets(&w->client_conf, MBEDTLS_SSL_SESSION_TICKETS_DISABLED);
    } else {
        TRY(mbedtls_ssl_ticket_setup(&w->tickets, mbedtls_ctr_drbg_random, &w->rng,
                                    MBEDTLS_CIPHER_AES_256_GCM, 86400));
        mbedtls_ssl_conf_session_tickets_cb(&w->server_conf, mbedtls_ssl_ticket_write,
                                          mbedtls_ssl_ticket_parse, &w->tickets);
        mbedtls_ssl_conf_tls13_enable_signal_new_session_tickets(&w->client_conf, 1);
        mbedtls_ssl_conf_new_session_tickets(&w->server_conf, 1);
    }
    return 0;
}
void local_world_free(struct local_world *w)
{
    mbedtls_ssl_config_free(&w->client_conf); mbedtls_ssl_config_free(&w->server_conf);
    mbedtls_ssl_cache_free(&w->cache); mbedtls_ssl_ticket_free(&w->tickets);
    mbedtls_x509_crt_free(&w->cert); mbedtls_pk_free(&w->key);
    mbedtls_ctr_drbg_free(&w->rng); mbedtls_entropy_free(&w->entropy);
}
int local_pair_init(struct local_world *w, struct local_pair *p)
{
    memset(p, 0, sizeof(*p));
    mbedtls_ssl_init(&p->client); mbedtls_ssl_init(&p->server);
    TRY(mbedtls_ssl_setup(&p->client, &w->client_conf));
    TRY(mbedtls_ssl_setup(&p->server, &w->server_conf));
    TRY(mbedtls_ssl_set_hostname(&p->client, "fixture.local"));
    mbedtls_ssl_set_bio(&p->client, p, client_send, client_recv, NULL);
    mbedtls_ssl_set_bio(&p->server, p, server_send, server_recv, NULL);
    return 0;
}
void local_pair_free(struct local_pair *p)
{ mbedtls_ssl_free(&p->client); mbedtls_ssl_free(&p->server); }
int local_pair_reset(struct local_pair *p)
{
    TRY(mbedtls_ssl_session_reset(&p->client)); TRY(mbedtls_ssl_session_reset(&p->server));
    memset(&p->c2s, 0, sizeof(p->c2s)); memset(&p->s2c, 0, sizeof(p->s2c));
    return 0;
}
static int transient(int r)
{ return r == 0 || r == MBEDTLS_ERR_SSL_WANT_READ || r == MBEDTLS_ERR_SSL_WANT_WRITE; }
int local_pair_handshake(struct local_pair *p)
{
    for (int i = 0; i < 20000; i++) {
        int r;
        if (!mbedtls_ssl_is_handshake_over(&p->client)) {
            r = mbedtls_ssl_handshake(&p->client); if (!transient(r)) return r;
        }
        if (!mbedtls_ssl_is_handshake_over(&p->server)) {
            r = mbedtls_ssl_handshake(&p->server); if (!transient(r)) return r;
        }
        if (mbedtls_ssl_is_handshake_over(&p->client) &&
            mbedtls_ssl_is_handshake_over(&p->server)) return 0;
    }
    return -1;
}
int local_pair_exchange(struct local_pair *p)
{
    const unsigned char msg[] = "policy-bound data";
    unsigned char b[128]; int r;
    r = mbedtls_ssl_write(&p->server, msg, sizeof(msg));
    if (r != (int)sizeof(msg)) return -2;
    for (int i = 0; i < 100; i++) {
        r = mbedtls_ssl_read(&p->client, b, sizeof(b));
        if (r == MBEDTLS_ERR_SSL_RECEIVED_NEW_SESSION_TICKET || transient(r)) continue;
        if (r != (int)sizeof(msg) || memcmp(b, msg, sizeof(msg))) return -3;
        r = mbedtls_ssl_write(&p->client, b, (size_t)r);
        if (r != (int)sizeof(msg)) return -4;
        r = mbedtls_ssl_read(&p->server, b, sizeof(b));
        return r == (int)sizeof(msg) && !memcmp(b, msg, sizeof(msg)) ? 0 : -5;
    }
    return -6;
}
int local_roundtrip(const mbedtls_ssl_session *src, mbedtls_ssl_session *dst)
{
    size_t n = 0; int r;
    r = mbedtls_ssl_session_save(src, NULL, 0, &n);
    if (r != MBEDTLS_ERR_SSL_BUFFER_TOO_SMALL || !n) return -7;
    unsigned char *buf = malloc(n); if (!buf) return -8;
    r = mbedtls_ssl_session_save(src, buf, n, &n);
    if (!r) r = mbedtls_ssl_session_load(dst, buf, n);
    free(buf); return r;
}
