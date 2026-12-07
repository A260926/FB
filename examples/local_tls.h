#ifndef LOCAL_TLS_H
#define LOCAL_TLS_H
#include "mbedtls/ssl.h"
#include "mbedtls/ssl_cache.h"
#include "mbedtls/ssl_ticket.h"
#include "mbedtls/entropy.h"
#include "mbedtls/ctr_drbg.h"
#include "mbedtls/x509_crt.h"
#include "mbedtls/pk.h"
struct pipe_buffer { unsigned char data[131072]; size_t used, sent; };
struct local_world {
    mbedtls_entropy_context entropy;
    mbedtls_ctr_drbg_context rng;
    mbedtls_pk_context key;
    mbedtls_x509_crt cert;
    mbedtls_ssl_config server_conf, client_conf;
    mbedtls_ssl_cache_context cache;
    mbedtls_ssl_ticket_context tickets;
    unsigned verify_calls;
    int reject_cert;
};
struct local_pair {
    mbedtls_ssl_context client, server;
    struct pipe_buffer c2s, s2c;
};
int local_world_init(struct local_world *w, int version);
void local_world_free(struct local_world *w);
int local_pair_init(struct local_world *w, struct local_pair *p);
void local_pair_free(struct local_pair *p);
int local_pair_handshake(struct local_pair *p);
int local_pair_exchange(struct local_pair *p);
int local_pair_reset(struct local_pair *p);
int local_roundtrip(const mbedtls_ssl_session *src, mbedtls_ssl_session *dst);
#endif
