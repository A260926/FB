/* Replay a captured client->broker byte stream through the broker's
 * packet__read() with a chosen arrival pattern, and print a digest of every
 * packet handed to handle__packet(). Used to compare chunked delivery. */
#include "config.h"

#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/time.h>

#include "mosquitto_broker_internal.h"
#include "mosquitto_internal.h"
#include "net_mosq.h"
#include "packet_mosq.h"
#include "send_mosq.h"
#include "util_mosq.h"

struct mosquitto_db db;

/* ---------- libcommon replacements ---------- */
void *mosquitto_malloc(size_t n){ return malloc(n); }
void *mosquitto_calloc(size_t a, size_t b){ return calloc(a, b); }
void *mosquitto_realloc(void *p, size_t n){ return realloc(p, n); }
void mosquitto_free(void *p){ free(p); }
char *mosquitto_strdup(const char *s){ return strdup(s); }
unsigned int mosquitto_varint_bytes(uint32_t w)
{
	if(w < 128) return 1;
	if(w < 16384) return 2;
	if(w < 2097152) return 3;
	if(w < 268435456) return 4;
	return 5;
}

/* ---------- broker stubs ---------- */
static int g_state = mosq_cs_active;
enum mosquitto_client_state mosquitto__get_state(struct mosquitto *mosq){ (void)mosq; return (enum mosquitto_client_state)g_state; }
bool net__is_connected(struct mosquitto *mosq){ (void)mosq; return true; }
ssize_t net__write(struct mosquitto *mosq, const void *buf, size_t count){ (void)mosq; (void)buf; return (ssize_t)count; }
int mux__add_out(struct mosquitto *c){ (void)c; return 0; }
int mux__remove_out(struct mosquitto *c){ (void)c; return 0; }
int keepalive__update(struct mosquitto *c){ (void)c; return 0; }
int log__printf(struct mosquitto *mosq, unsigned int level, const char *fmt, ...){ (void)mosq; (void)level; (void)fmt; return 0; }
int send__disconnect(struct mosquitto *mosq, uint8_t reason_code, const mosquitto_property *properties){ (void)mosq; (void)reason_code; (void)properties; return 0; }

/* ---------- event log ---------- */
static uint64_t g_digest;
static long g_events;
static int g_verbose;
static int g_bad_pos;

static uint64_t fnv(uint64_t h, const void *p, size_t n)
{
	const uint8_t *b = p;
	for(size_t i=0; i<n; i++){ h ^= b[i]; h *= 1099511628211ULL; }
	return h;
}

int handle__packet(struct mosquitto *mosq)
{
	uint8_t cmd = mosq->in_packet.command;
	uint32_t len = mosq->in_packet.remaining_length;
	uint64_t ph = fnv(1469598103934665603ULL, mosq->in_packet.payload ? (const void *)mosq->in_packet.payload : (const void *)"", mosq->in_packet.payload ? len : 0);
	if(len > 0 && !mosq->in_packet.payload) ph ^= 0xdeadULL;
	if(mosq->in_packet.pos != 0) g_bad_pos = 1;
	g_digest = fnv(g_digest, &cmd, 1);
	g_digest = fnv(g_digest, &len, 4);
	g_digest = fnv(g_digest, &ph, 8);
	g_events++;
	if(g_verbose) printf("  ev %ld cmd=%02X len=%u h=%016llx\n", g_events, cmd, len, (unsigned long long)ph);
	return 0;
}

/* ---------- scripted socket ---------- */
static uint8_t *g_pend;      /* bytes that have "arrived" but not been read */
static size_t g_pend_len, g_pend_off, g_pend_cap;

ssize_t net__read(struct mosquitto *mosq, void *buf, size_t count)
{
	(void)mosq;
	size_t avail = g_pend_len - g_pend_off;
	if(avail == 0){ errno = EAGAIN; return -1; }
	if(count > avail) count = avail;
	memcpy(buf, g_pend + g_pend_off, count);
	g_pend_off += count;
	return (ssize_t)count;
}

static void arrive(const uint8_t *p, size_t n)
{
	if(g_pend_off > 0){
		memmove(g_pend, g_pend + g_pend_off, g_pend_len - g_pend_off);
		g_pend_len -= g_pend_off; g_pend_off = 0;
	}
	if(g_pend_len + n > g_pend_cap){
		g_pend_cap = (g_pend_len + n) * 2;
		g_pend = realloc(g_pend, g_pend_cap);
	}
	memcpy(g_pend + g_pend_len, p, n);
	g_pend_len += n;
}

/* ---------- plans ---------- */
static uint64_t rng_s;
static uint64_t rng(void){ rng_s ^= rng_s << 13; rng_s ^= rng_s >> 7; rng_s ^= rng_s << 17; return rng_s; }

struct plan { int kind; long a, b; uint64_t seed; long *cuts; long ncuts; long ci; };

static long next_chunk(struct plan *pl, long off, long total)
{
	long n;
	switch(pl->kind){
		case 0: n = total - off; break;
		case 1: n = pl->a; break;
		case 2: n = pl->a + (long)(rng() % (uint64_t)(pl->b - pl->a + 1)); break;
		default:
			while(pl->ci < pl->ncuts && pl->cuts[pl->ci] <= off) pl->ci++;
			n = (pl->ci < pl->ncuts) ? pl->cuts[pl->ci] - off : total - off;
			break;
	}
	if(n < 1) n = 1;
	if(n > total - off) n = total - off;
	return n;
}

static int parse_plan(const char *spec, struct plan *pl)
{
	memset(pl, 0, sizeof(*pl));
	if(!strcmp(spec, "whole")){ pl->kind = 0; return 0; }
	if(!strncmp(spec, "fixed:", 6)){ pl->kind = 1; pl->a = atol(spec+6); return pl->a < 1; }
	if(!strncmp(spec, "rand:", 5)){
		unsigned long long s;
		pl->kind = 2;
		if(sscanf(spec+5, "%ld:%ld:%llu", &pl->a, &pl->b, &s) != 3) return 1;
		pl->seed = s ? s : 88172645463325252ULL;
		return 0;
	}
	if(!strncmp(spec, "cuts:", 5)){
		FILE *f = fopen(spec+5, "r");
		long v, cap = 1024;
		if(!f) return 1;
		pl->kind = 3; pl->cuts = malloc(sizeof(long)*cap);
		while(fscanf(f, "%ld", &v) == 1){
			if(pl->ncuts == cap){ cap *= 2; pl->cuts = realloc(pl->cuts, sizeof(long)*cap); }
			pl->cuts[pl->ncuts++] = v;
		}
		fclose(f);
		return 0;
	}
	return 1;
}

static uint8_t *load(const char *path, long *len)
{
	FILE *f = fopen(path, "rb");
	uint8_t *b;
	if(!f){ perror(path); exit(3); }
	fseek(f, 0, SEEK_END); *len = ftell(f); fseek(f, 0, SEEK_SET);
	b = malloc((size_t)*len + 1);
	if(fread(b, 1, (size_t)*len, f) != (size_t)*len){ exit(3); }
	fclose(f);
	return b;
}

static void ctx_init(struct mosquitto *ctx, int proto)
{
	memset(ctx, 0, sizeof(*ctx));
	ctx->protocol = (enum mosquitto__protocol)proto;
	ctx->in_packet.packet_buffer_size = 4096;
	ctx->in_packet.packet_buffer = calloc(1, 4096);
	ctx->in_packet.remaining_mult = 1;
	ctx->address = "replay";
}

static void ctx_free(struct mosquitto *ctx)
{
	packet__cleanup(&ctx->in_packet);
	free(ctx->in_packet.packet_buffer);
}

/* Feed `data` according to `pl`. Returns final rc (0 ok, >0 error, -2 stall). */
static int run_once(const uint8_t *data, long total, int proto, struct plan *pl)
{
	static struct mosquitto ctx;
	long off = 0;
	int rc = 0;

	ctx_init(&ctx, proto);
	g_pend_len = g_pend_off = 0;
	rng_s = pl->seed ? pl->seed : 88172645463325252ULL;
	pl->ci = 0;
	g_digest = 1469598103934665603ULL;
	g_events = 0;

	while(off < total && rc == 0){
		long n = next_chunk(pl, off, total);
		arrive(data + off, (size_t)n);
		off += n;
		/* level triggered: keep signalling readable while bytes are pending */
		int spins = 0;
		while(g_pend_len - g_pend_off > 0){
			size_t before = g_pend_off;
			rc = packet__read(&ctx);
			if(rc) break;
			if(g_pend_off == before){
				if(++spins > 4){ rc = -2; break; }
			}else{
				spins = 0;
			}
		}
	}
	ctx_free(&ctx);
	return rc;
}

static double cpu_now(void)
{
	struct rusage ru;
	getrusage(RUSAGE_SELF, &ru);
	return ru.ru_utime.tv_sec + ru.ru_utime.tv_usec/1e6 + ru.ru_stime.tv_sec + ru.ru_stime.tv_usec/1e6;
}

int main(int argc, char **argv)
{
	db.config = calloc(1, sizeof(struct mosquitto__config));
	db.config->packet_max_auth = 100000;
	db.config->packet_max_connect = 100000;
	db.config->packet_max_sub = 100000;
	db.config->packet_max_simple = 10000;
	db.config->max_packet_size = 0;
	db.config->packet_buffer_size = 4096;

	if(argc >= 5 && !strcmp(argv[1], "check")){
		/* check <stream> <proto> <plan>... : one line per plan */
		long total;
		uint8_t *data = load(argv[2], &total);
		int proto = atoi(argv[3]);
		g_verbose = getenv("REPLAY_VERBOSE") != NULL;
		for(int i=4; i<argc; i++){
			struct plan pl;
			if(parse_plan(argv[i], &pl)){ fprintf(stderr, "bad plan %s\n", argv[i]); return 3; }
			g_bad_pos = 0;
			int rc = run_once(data, total, proto, &pl);
			printf("%s events=%ld digest=%016llx rc=%d%s\n", argv[i], g_events, (unsigned long long)g_digest, rc, g_bad_pos ? " badpos" : "");
			free(pl.cuts);
		}
		return 0;
	}
	if(argc >= 6 && !strcmp(argv[1], "bench")){
		/* bench <stream> <proto> <plan> <reps> : CPU seconds */
		long total;
		uint8_t *data = load(argv[2], &total);
		int proto = atoi(argv[3]);
		int reps = atoi(argv[5]);
		struct plan pl;
		if(parse_plan(argv[4], &pl)) return 3;
		run_once(data, total, proto, &pl);
		double t0 = cpu_now();
		int rc = 0;
		for(int r=0; r<reps; r++) rc |= run_once(data, total, proto, &pl);
		double t1 = cpu_now();
		printf("cpu=%.6f events=%ld rc=%d mbps=%.2f\n", t1-t0, g_events, rc, (double)total*reps/(t1-t0)/1048576.0);
		return 0;
	}
	fprintf(stderr, "usage: %s check <stream> <proto> <plan>... | bench <stream> <proto> <plan> <reps>\n", argv[0]);
	return 2;
}
