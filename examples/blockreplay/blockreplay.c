/*
 * blockreplay: feed a recorded sequence of CoAP datagrams (as sent by a LwM2M
 * server) into a client-mode wakaama context and print what the client does.
 *
 * Trace format: one datagram per line, hex encoded (whitespace ignored).
 * Lines starting with '#' are comments.
 *
 * Output:
 *   RESP mid=<mid> code=<c.dd> [block1=<num>/<more>/<size>]
 *   WRITE /<obj>/<inst>/<res> len=<bytes> fnv1a=<hash>
 *   HEAP peak=<bytes> live=<bytes> allocs=<count>
 *
 * The client exposes object 31024 ("bulk data"), instances 0..15, each
 * accepting opaque writes on any resource id.
 */

#include "liblwm2m.h"

#include <ctype.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define BULK_OBJECT_ID 31024
#define BULK_INSTANCES 16

/* ---------- heap accounting ---------- */

typedef struct {
    size_t size;
    size_t pad;
} alloc_hdr_t;

static size_t g_live = 0;
static size_t g_peak = 0;
static size_t g_allocs = 0;

void *lwm2m_malloc(size_t s) {
    alloc_hdr_t *h = malloc(sizeof(alloc_hdr_t) + s);
    if (h == NULL)
        return NULL;
    h->size = s;
    g_live += s;
    g_allocs++;
    if (g_live > g_peak)
        g_peak = g_live;
    return h + 1;
}

void lwm2m_free(void *p) {
    if (p == NULL)
        return;
    alloc_hdr_t *h = ((alloc_hdr_t *)p) - 1;
    g_live -= h->size;
    free(h);
}

char *lwm2m_strdup(const char *str) {
    if (str == NULL)
        return NULL;
    size_t len = strlen(str) + 1;
    char *buf = lwm2m_malloc(len);
    if (buf != NULL)
        memcpy(buf, str, len);
    return buf;
}

int lwm2m_strncmp(const char *s1, const char *s2, size_t n) { return strncmp(s1, s2, n); }

int lwm2m_strcasecmp(const char *s1, const char *s2) {
    while (*s1 && *s2) {
        int d = tolower((unsigned char)*s1) - tolower((unsigned char)*s2);
        if (d != 0)
            return d;
        s1++;
        s2++;
    }
    return tolower((unsigned char)*s1) - tolower((unsigned char)*s2);
}

static time_t g_now = 1000;
time_t lwm2m_gettime(void) { return g_now; }

int lwm2m_seed(void) { return 4242; }

void lwm2m_printf(const char *format, ...) {
    va_list ap;
    va_start(ap, format);
    vfprintf(stderr, format, ap);
    va_end(ap);
}

/* ---------- fake transport ---------- */

static int g_session = 1;

void *lwm2m_connect_server(uint16_t secObjInstID, void *userData) {
    (void)secObjInstID;
    (void)userData;
    return &g_session;
}

void lwm2m_close_connection(void *sessionH, void *userData) {
    (void)sessionH;
    (void)userData;
}

bool lwm2m_session_is_equal(void *session1, void *session2, void *userData) {
    (void)userData;
    return session1 == session2;
}

static uint32_t read_uint(const uint8_t *p, size_t len) {
    uint32_t v = 0;
    for (size_t i = 0; i < len; i++)
        v = (v << 8) | p[i];
    return v;
}

uint8_t lwm2m_buffer_send(void *sessionH, uint8_t *buffer, size_t length, void *userData) {
    (void)sessionH;
    (void)userData;
    if (length < 4) {
        printf("RESP malformed len=%zu\n", length);
        return COAP_NO_ERROR;
    }
    uint8_t code = buffer[1];
    uint16_t mid = (uint16_t)((buffer[2] << 8) | buffer[3]);
    size_t pos = 4 + (buffer[0] & 0x0F);
    unsigned opt = 0;
    int have_block1 = 0;
    uint32_t b1 = 0;
    while (pos < length && buffer[pos] != 0xFF) {
        unsigned delta = buffer[pos] >> 4;
        unsigned olen = buffer[pos] & 0x0F;
        pos++;
        if (delta == 13) {
            delta = 13 + buffer[pos++];
        } else if (delta == 14) {
            delta = 269 + ((buffer[pos] << 8) | buffer[pos + 1]);
            pos += 2;
        }
        if (olen == 13) {
            olen = 13 + buffer[pos++];
        } else if (olen == 14) {
            olen = 269 + ((buffer[pos] << 8) | buffer[pos + 1]);
            pos += 2;
        }
        opt += delta;
        if (pos + olen > length)
            break;
        if (opt == 27) {
            have_block1 = 1;
            b1 = read_uint(buffer + pos, olen);
        }
        pos += olen;
    }
    printf("RESP mid=%u code=%u.%02u", mid, code >> 5, code & 0x1F);
    if (have_block1) {
        printf(" block1=%u/%u/%u", b1 >> 4, (b1 >> 3) & 1, 16u << (b1 & 7));
    }
    printf("\n");
    return COAP_NO_ERROR;
}

/* ---------- bulk data object ---------- */

static uint32_t fnv1a(const uint8_t *p, size_t n) {
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < n; i++) {
        h ^= p[i];
        h *= 16777619u;
    }
    return h;
}

static uint8_t bulk_write(lwm2m_context_t *contextP, uint16_t instanceId, int numData, lwm2m_data_t *dataArray,
                          lwm2m_object_t *objectP, lwm2m_write_type_t writeType) {
    (void)contextP;
    (void)writeType;
    for (int i = 0; i < numData; i++) {
        const uint8_t *buf = NULL;
        size_t len = 0;
        if (dataArray[i].type == LWM2M_TYPE_OPAQUE || dataArray[i].type == LWM2M_TYPE_STRING) {
            buf = dataArray[i].value.asBuffer.buffer;
            len = dataArray[i].value.asBuffer.length;
        }
        printf("WRITE /%u/%u/%u len=%zu fnv1a=%08x\n", objectP->objID, instanceId, dataArray[i].id, len,
               buf ? fnv1a(buf, len) : 0u);
    }
    return COAP_204_CHANGED;
}

static lwm2m_object_t *make_bulk_object(void) {
    lwm2m_object_t *obj = calloc(1, sizeof(lwm2m_object_t));
    obj->objID = BULK_OBJECT_ID;
    for (int i = BULK_INSTANCES - 1; i >= 0; i--) {
        lwm2m_list_t *inst = calloc(1, sizeof(lwm2m_list_t));
        inst->id = (uint16_t)i;
        obj->instanceList = LWM2M_LIST_ADD(obj->instanceList, inst);
    }
    obj->writeFunc = bulk_write;
    return obj;
}

/* ---------- trace replay ---------- */

static int hexval(int c) {
    if (c >= '0' && c <= '9')
        return c - '0';
    c = tolower(c);
    if (c >= 'a' && c <= 'f')
        return c - 'a' + 10;
    return -1;
}

int main(int argc, char **argv) {
    if (argc != 2) {
        fprintf(stderr, "usage: %s <trace.hex>\n", argv[0]);
        return 2;
    }
    FILE *f = fopen(argv[1], "r");
    if (f == NULL) {
        perror(argv[1]);
        return 2;
    }

    lwm2m_context_t *ctx = lwm2m_init(NULL);
    if (ctx == NULL) {
        fprintf(stderr, "lwm2m_init failed\n");
        return 1;
    }
    ctx->objectList = (lwm2m_object_t *)LWM2M_LIST_ADD(ctx->objectList, make_bulk_object());

    lwm2m_server_t *srv = lwm2m_malloc(sizeof(lwm2m_server_t));
    memset(srv, 0, sizeof(*srv));
    srv->secObjInstID = 1;
    srv->shortID = 123;
    srv->lifetime = 300;
    srv->binding = BINDING_U;
    srv->sessionH = &g_session;
    srv->status = STATE_REGISTERED;
    ctx->serverList = (lwm2m_server_t *)LWM2M_LIST_ADD(ctx->serverList, srv);

    size_t cap = 1 << 16;
    char *line = malloc(cap);
    uint8_t *pkt = malloc(cap);
    size_t datagrams = 0;
    while (fgets(line, (int)cap, f) != NULL) {
        if (line[0] == '#')
            continue;
        size_t n = 0;
        int hi = -1;
        for (char *p = line; *p; p++) {
            int v = hexval((unsigned char)*p);
            if (v < 0)
                continue;
            if (hi < 0) {
                hi = v;
            } else {
                pkt[n++] = (uint8_t)((hi << 4) | v);
                hi = -1;
            }
        }
        if (n == 0)
            continue;
        datagrams++;
        lwm2m_handle_packet(ctx, pkt, n, &g_session);
        g_now++;
    }
    fclose(f);
    free(line);
    free(pkt);

    printf("HEAP peak=%zu live=%zu allocs=%zu datagrams=%zu\n", g_peak, g_live, g_allocs, datagrams);
    return 0;
}
