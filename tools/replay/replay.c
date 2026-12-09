// Copyright 2026 The NATS Authors
// Licensed under the Apache License, Version 2.0 (the "License");
// you may not use this file except in compliance with the License.
// You may obtain a copy of the License at
//
// http://www.apache.org/licenses/LICENSE-2.0
//
// Unless required by applicable law or agreed to in writing, software
// distributed under the License is distributed on an "AS IS" BASIS,
// WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
// See the License for the specific language governing permissions and
// limitations under the License.

// Protocol replay: feeds a recorded server-to-client byte stream to the
// protocol parser, once as a single read and then cut into small reads, and
// compares what the connection layer receives. Heap calls made by the
// library code while parsing are counted (see run.sh).

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

#include "natsp.h"
#include "parser.h"

static long heapCalls = 0;

void *rp_malloc(size_t n)             { heapCalls++; return malloc(n); }
void *rp_calloc(size_t c, size_t n)   { heapCalls++; return calloc(c, n); }
void *rp_realloc(void *p, size_t n)   { heapCalls++; return realloc(p, n); }
void  rp_free(void *p)                { free(p); }
char *rp_strdup(const char *s)        { heapCalls++; return strdup(s); }

void natsMutex_Lock(natsMutex *m)   { (void) m; }
void natsMutex_Unlock(natsMutex *m) { (void) m; }

natsStatus
nats_setErrorReal(const char *fileName, const char *funcName, int line,
                  natsStatus errSts, const char *errTxtFmt, ...)
{
    (void) fileName; (void) funcName; (void) line; (void) errTxtFmt;
    return errSts;
}

natsStatus
nats_updateErrStack(natsStatus err, const char *func)
{
    (void) func;
    return err;
}

// ---------------------------------------------------------------- recorder
typedef struct
{
    char    *data;
    size_t  len;
    size_t  cap;
    int     count;

} rec;

static rec *cur = NULL;

static void
_put(const char *p, size_t n)
{
    if (cur->len + n + 1 > cur->cap)
    {
        cur->cap = (cur->len + n + 1) * 2;
        cur->data = realloc(cur->data, cur->cap);
    }
    memcpy(cur->data + cur->len, p, n);
    cur->len += n;
    cur->data[cur->len] = '\0';
}

static void
_event(const char *kind, const char *a, int alen, const char *b, int blen)
{
    char hdr[64];
    snprintf(hdr, sizeof(hdr), "%s %d|", kind, alen);
    _put(hdr, strlen(hdr));
    _put(a, (size_t) alen);
    if (b != NULL)
    {
        snprintf(hdr, sizeof(hdr), "|%d|", blen);
        _put(hdr, strlen(hdr));
        _put(b, (size_t) blen);
    }
    _put("\n", 1);
    cur->count++;
}

natsStatus
natsConn_processMsg(natsConnection *nc, char *buf, int bufLen)
{
    natsParser  *ps = nc->ps;
    char        args[512];
    int         n;

    n = snprintf(args, sizeof(args), "%.*s %.*s %lld %d",
                 natsBuf_Len(ps->ma.subject), natsBuf_Data(ps->ma.subject),
                 (ps->ma.reply != NULL ? natsBuf_Len(ps->ma.reply) : 1),
                 (ps->ma.reply != NULL ? natsBuf_Data(ps->ma.reply) : "-"),
                 (long long) ps->ma.sid, ps->ma.hdr);
    _event("MSG", args, n, buf, bufLen);
    return NATS_OK;
}

void natsConn_processOK(natsConnection *nc)   { (void) nc; _event("+OK", "", 0, NULL, 0); }
void natsConn_processPing(natsConnection *nc) { (void) nc; _event("PING", "", 0, NULL, 0); }
void natsConn_processPong(natsConnection *nc) { (void) nc; _event("PONG", "", 0, NULL, 0); }

void
natsConn_processErr(natsConnection *nc, char *buf, int bufLen)
{
    (void) nc;
    _event("-ERR", buf, bufLen, NULL, 0);
}

void
natsConn_processAsyncINFO(natsConnection *nc, char *buf, int len)
{
    (void) nc;
    _event("INFO", buf, len, NULL, 0);
}

// ----------------------------------------------------------------- capture
static char     *cap = NULL;
static size_t   capLen = 0;

static void
_add(const char *s, size_t n)
{
    cap = realloc(cap, capLen + n);
    memcpy(cap + capLen, s, n);
    capLen += n;
}

static void
_adds(const char *s)
{
    _add(s, strlen(s));
}

static void
_buildCapture(void)
{
    char    line[256];
    int     i, k;

    _adds("INFO {\"server_id\":\"NCEDGE01\",\"version\":\"2.11.4\",\"proto\":1,"
          "\"headers\":true,\"max_payload\":1048576}\r\n");
    for (k = 0; k < 3; k++)
    {
        for (i = 0; i < 40; i++)
        {
            char payload[128];
            int  pl = snprintf(payload, sizeof(payload), "{\"seq\":%d,\"px\":%d.%02d}", k * 100 + i, 100 + i, i);

            if (i % 3 == 0)
            {
                const char *h = "NATS/1.0\r\nNats-Msg-Id: m-%d\r\n\r\n";
                char        hb[64];
                int         hl = snprintf(hb, sizeof(hb), h, i);

                snprintf(line, sizeof(line), "HMSG quotes.%d 2 %d %d\r\n", i % 7, hl, hl + pl);
                _adds(line);
                _add(hb, (size_t) hl);
            }
            else
            {
                snprintf(line, sizeof(line), "MSG quotes.%d 1 _INBOX.r%d %d\r\n", i % 7, i, pl);
                _adds(line);
            }
            _add(payload, (size_t) pl);
            _adds("\r\n");
            if (i == 20)
                _adds("PING\r\n");
        }
        // Cluster topology change: the server pushes the full URL list.
        _adds("INFO {\"server_id\":\"NCEDGE01\",\"connect_urls\":[");
        for (i = 0; i < 2500 * (k + 1); i++)
        {
            snprintf(line, sizeof(line), "%s\"10.%d.%d.%d:4222\"", (i ? "," : ""),
                     (i >> 16) & 255, (i >> 8) & 255, i & 255);
            _adds(line);
        }
        _adds("],\"ldm\":false}\r\n");
        _adds("-ERR 'Stale Connection'\r\n");
        _adds("PONG\r\n+OK\r\n");
    }
}

// -------------------------------------------------------------------- feed
static uint64_t rng = 0x2545F4914F6CDD1DULL;

static int
_rand(int lo, int hi)
{
    rng ^= rng << 13; rng ^= rng >> 7; rng ^= rng << 17;
    return lo + (int) (rng % (uint64_t) (hi - lo + 1));
}

static natsStatus
_feed(rec *r, int lo, int hi, long *calls)
{
    natsConnection  *nc = calloc(1, sizeof(natsConnection));
    natsStatus      s   = natsParser_Create(&(nc->ps));
    size_t          off = 0;
    long            before;

    cur = r;
    before = heapCalls;
    while ((s == NATS_OK) && (off < capLen))
    {
        size_t  n = (lo <= 0 ? capLen : (size_t) _rand(lo, hi));
        char    *chunk;

        if (n > capLen - off)
            n = capLen - off;
        chunk = malloc(n);
        memcpy(chunk, cap + off, n);
        s = natsParser_Parse(nc, chunk, (int) n);
        free(chunk);
        off += n;
    }
    *calls = heapCalls - before;
    natsParser_Destroy(nc->ps);
    free(nc);
    return s;
}

static void
_printEscaped(const char *p, size_t n)
{
    size_t i;
    for (i = 0; i < n; i++)
    {
        unsigned char c = (unsigned char) p[i];
        if (c == '\r')
            printf("\\r");
        else if (c == '\n')
            printf("\\n");
        else if ((c < 32) || (c > 126))
            printf("\\x%02x", c);
        else
            putchar(c);
    }
}

static void
_firstDiff(rec *a, rec *b)
{
    const char *pa = a->data, *pb = b->data;
    int        idx = 0;

    while ((pa != NULL) && (pb != NULL) && (*pa != '\0') && (*pb != '\0'))
    {
        const char *ea = strchr(pa, '\n'), *eb = strchr(pb, '\n');
        size_t     la, lb;

        // Event payloads may contain newlines: compare up to the length field.
        la = (ea ? (size_t) (ea - pa) : strlen(pa));
        lb = (eb ? (size_t) (eb - pb) : strlen(pb));
        if ((la != lb) || (memcmp(pa, pb, la) != 0))
        {
            printf("    first difference near event #%d\n      single read: ", idx);
            _printEscaped(pa, la > 120 ? 120 : la);
            printf("\n      small reads: ");
            _printEscaped(pb, lb > 120 ? 120 : lb);
            printf("\n");
            return;
        }
        pa = (ea ? ea + 1 : pa + la);
        pb = (eb ? eb + 1 : pb + lb);
        idx++;
    }
}

int
main(int argc, char **argv)
{
    int     rounds = (argc > 1 ? atoi(argv[1]) : 20);
    int     lo     = (argc > 2 ? atoi(argv[2]) : 1);
    int     hi     = (argc > 3 ? atoi(argv[3]) : 16);
    rec     ref    = {0};
    long    calls  = 0;
    long    total  = 0;
    int     bad    = 0, r;

    _buildCapture();
    if (_feed(&ref, 0, 0, &calls) != NATS_OK)
    {
        printf("single read: parse error\n");
        return 1;
    }
    printf("capture: %zu bytes, %d events\n", capLen, ref.count);
    printf("single read: heap calls %ld\n", calls);

    for (r = 0; r < rounds; r++)
    {
        rec         got = {0};
        natsStatus  s   = _feed(&got, lo, hi, &calls);

        total += calls;
        if ((s != NATS_OK) || (got.len != ref.len) || (memcmp(got.data, ref.data, ref.len) != 0))
        {
            bad++;
            printf("  round %d: %s, %d events\n", r + 1,
                   (s != NATS_OK ? "parse error" : "events differ"), got.count);
            if (s == NATS_OK)
                _firstDiff(&ref, &got);
        }
        free(got.data);
    }
    printf("%d-%d byte reads: %d/%d rounds differ from the single read, "
           "heap calls per round %.1f\n", lo, hi, bad, rounds, (double) total / rounds);
    free(ref.data);
    return (bad == 0 ? 0 : 3);
}
