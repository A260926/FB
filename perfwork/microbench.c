/* Microbenchmark: candidate addmul kernels for GF(2^8) poly 0x11d.
   Build: clang -O2 -arch arm64 microbench.c -o microbench
   All kernels must produce identical output. */
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <arm_neon.h>

typedef unsigned char gf;
static gf gf_mul_table[256][256];
static gf gf_exp[510];
static int gf_log[256];

static gf modnn(int x) { while (x >= 255) { x -= 255; x = (x >> 8) + (x & 255);} return x; }

static void init_tables(void) {
    const char *Pp = "101110001";
    int i; gf mask = 1;
    gf_exp[8] = 0;
    for (i = 0; i < 8; i++, mask <<= 1) {
        gf_exp[i] = mask; gf_log[gf_exp[i]] = i;
        if (Pp[i] == '1') gf_exp[8] ^= mask;
    }
    gf_log[gf_exp[8]] = 8;
    mask = 1 << 7;
    for (i = 9; i < 255; i++) {
        if (gf_exp[i-1] >= mask) gf_exp[i] = gf_exp[8] ^ ((gf_exp[i-1] ^ mask) << 1);
        else gf_exp[i] = gf_exp[i-1] << 1;
        gf_log[gf_exp[i]] = i;
    }
    gf_log[0] = 255;
    for (i = 0; i < 255; i++) gf_exp[i+255] = gf_exp[i];
    int a, b;
    for (a = 0; a < 256; a++)
        for (b = 0; b < 256; b++)
            gf_mul_table[a][b] = gf_exp[modnn(gf_log[a] + gf_log[b])];
    for (b = 0; b < 256; b++) gf_mul_table[0][b] = gf_mul_table[b][0] = 0;
}

/* ---- scalar baseline (zfec) ---- */
static void addmul_scalar(gf *dst, const gf *src, gf c, size_t sz) {
    const gf *t = gf_mul_table[c];
    size_t i = 0;
    for (; i + 16 <= sz; i += 16) {
        dst[i+0] ^= t[src[i+0]]; dst[i+1] ^= t[src[i+1]];
        dst[i+2] ^= t[src[i+2]]; dst[i+3] ^= t[src[i+3]];
        dst[i+4] ^= t[src[i+4]]; dst[i+5] ^= t[src[i+5]];
        dst[i+6] ^= t[src[i+6]]; dst[i+7] ^= t[src[i+7]];
        dst[i+8] ^= t[src[i+8]]; dst[i+9] ^= t[src[i+9]];
        dst[i+10] ^= t[src[i+10]]; dst[i+11] ^= t[src[i+11]];
        dst[i+12] ^= t[src[i+12]]; dst[i+13] ^= t[src[i+13]];
        dst[i+14] ^= t[src[i+14]]; dst[i+15] ^= t[src[i+15]];
    }
    for (; i < sz; i++) dst[i] ^= t[src[i]];
}

/* ---- NEON nibble lookup (vqtbl1q) ---- */
static void addmul_neon_tbl(gf *dst, const gf *src, gf c, size_t sz) {
    uint8x16_t lo, hi;
    {
        gf tl[16], th[16];
        for (int n = 0; n < 16; n++) { tl[n] = gf_mul_table[c][n]; th[n] = gf_mul_table[c][n << 4]; }
        lo = vld1q_u8(tl); hi = vld1q_u8(th);
    }
    const uint8x16_t mask = vdupq_n_u8(0x0f);
    size_t i = 0;
    for (; i + 16 <= sz; i += 16) {
        uint8x16_t v = vld1q_u8(src + i);
        uint8x16_t prod = veorq_u8(vqtbl1q_u8(lo, vandq_u8(v, mask)),
                                   vqtbl1q_u8(hi, vshrq_n_u8(v, 4)));
        vst1q_u8(dst + i, veorq_u8(vld1q_u8(dst + i), prod));
    }
    for (; i < sz; i++) dst[i] ^= gf_mul_table[c][src[i]];
}

/* ---- NEON PMULL carry-less multiply + 2-stage 0x11d reduction ---- */
static inline uint8x16_t gfprod_vec(uint8x16_t v, uint8x16_t cv) {
    poly8x16_t pv = vreinterpretq_p8_u8(v);
    poly8x16_t pc = vreinterpretq_p8_u8(cv);
    poly16x8_t p0 = vmull_p8(vget_low_p8(pv), vget_low_p8(pc));
    poly16x8_t p1 = vmull_high_p8(pv, pc);
    const poly8x8_t red = vdup_n_p8(0x1d);
    uint8x8_t p0hi = vreinterpret_u8_u16(vshrn_n_u16(vreinterpretq_u16_p16(p0), 8));
    uint8x8_t p1hi = vreinterpret_u8_u16(vshrn_n_u16(vreinterpretq_u16_p16(p1), 8));
    poly16x8_t t0 = vmull_p8(p0hi, red);
    poly16x8_t t1 = vmull_p8(p1hi, red);
    uint8x8_t t0hi = vreinterpret_u8_u16(vshrn_n_u16(vreinterpretq_u16_p16(t0), 8));
    uint8x8_t t1hi = vreinterpret_u8_u16(vshrn_n_u16(vreinterpretq_u16_p16(t1), 8));
    poly16x8_t u0 = vmull_p8(t0hi, red);
    poly16x8_t u1 = vmull_p8(t1hi, red);
    uint16x8_t r0 = veorq_u16(veorq_u16(vreinterpretq_u16_p16(p0), vreinterpretq_u16_p16(t0)),
                              vreinterpretq_u16_p16(u0));
    uint16x8_t r1 = veorq_u16(veorq_u16(vreinterpretq_u16_p16(p1), vreinterpretq_u16_p16(t1)),
                              vreinterpretq_u16_p16(u1));
    return vcombine_u8(vmovn_u16(r0), vmovn_u16(r1));
}

static void addmul_neon_pmull(gf *dst, const gf *src, gf c, size_t sz) {
    uint8x16_t cv = vdupq_n_u8(c);
    size_t i = 0;
    for (; i + 16 <= sz; i += 16) {
        uint8x16_t v = vld1q_u8(src + i);
        uint8x16_t prod = gfprod_vec(v, cv);
        vst1q_u8(dst + i, veorq_u8(vld1q_u8(dst + i), prod));
    }
    for (; i < sz; i++) dst[i] ^= gf_mul_table[c][src[i]];
}

/* ---- NEON nibble, 4-way unrolled (64 bytes/iter) ---- */
static void addmul_neon_tbl4(gf *dst, const gf *src, gf c, size_t sz) {
    gf tl[16], th[16];
    for (int n = 0; n < 16; n++) { tl[n] = gf_mul_table[c][n]; th[n] = gf_mul_table[c][n << 4]; }
    uint8x16_t lo = vld1q_u8(tl), hi = vld1q_u8(th);
    const uint8x16_t mask = vdupq_n_u8(0x0f);
    size_t i = 0;
    for (; i + 64 <= sz; i += 64) {
        uint8x16_t v0 = vld1q_u8(src+i), v1 = vld1q_u8(src+i+16), v2 = vld1q_u8(src+i+32), v3 = vld1q_u8(src+i+48);
        uint8x16_t p0 = veorq_u8(vqtbl1q_u8(lo, vandq_u8(v0, mask)), vqtbl1q_u8(hi, vshrq_n_u8(v0, 4)));
        uint8x16_t p1 = veorq_u8(vqtbl1q_u8(lo, vandq_u8(v1, mask)), vqtbl1q_u8(hi, vshrq_n_u8(v1, 4)));
        uint8x16_t p2 = veorq_u8(vqtbl1q_u8(lo, vandq_u8(v2, mask)), vqtbl1q_u8(hi, vshrq_n_u8(v2, 4)));
        uint8x16_t p3 = veorq_u8(vqtbl1q_u8(lo, vandq_u8(v3, mask)), vqtbl1q_u8(hi, vshrq_n_u8(v3, 4)));
        vst1q_u8(dst+i,    veorq_u8(vld1q_u8(dst+i), p0));
        vst1q_u8(dst+i+16, veorq_u8(vld1q_u8(dst+i+16), p1));
        vst1q_u8(dst+i+32, veorq_u8(vld1q_u8(dst+i+32), p2));
        vst1q_u8(dst+i+48, veorq_u8(vld1q_u8(dst+i+48), p3));
    }
    for (; i + 16 <= sz; i += 16) {
        uint8x16_t v = vld1q_u8(src + i);
        uint8x16_t prod = veorq_u8(vqtbl1q_u8(lo, vandq_u8(v, mask)), vqtbl1q_u8(hi, vshrq_n_u8(v, 4)));
        vst1q_u8(dst + i, veorq_u8(vld1q_u8(dst + i), prod));
    }
    for (; i < sz; i++) dst[i] ^= gf_mul_table[c][src[i]];
}

static double now_s(void) { struct timespec ts; clock_gettime(CLOCK_UPTIME_RAW, &ts); return ts.tv_sec + ts.tv_nsec*1e-9; }

typedef void (*addmul_fn)(gf*, const gf*, gf, size_t);

static double bench(addmul_fn fn, gf *dst, const gf *src, size_t sz, int k, int reps) {
    gf cs[256];
    for (int j = 0; j < k; j++) cs[j] = (gf)(j*7+3);
    double best = 1e9;
    for (int trial = 0; trial < 5; trial++) {
        double t0 = now_s();
        for (int r = 0; r < reps; r++)
            for (int j = 0; j < k; j++)
                fn(dst, src, cs[j], sz);
    double dt = now_s() - t0;
        if (dt < best) best = dt;
    }
    return best;
}

int main(void) {
    init_tables();
    size_t sizes[] = {300, 8192};
    int ks[] = {100, 64, 16, 6};
    for (size_t si = 0; si < 2; si++) {
        size_t sz = sizes[si];
        gf *src = malloc(sz), *d0 = calloc(1, sz), *d1 = calloc(1, sz), *d2 = calloc(1, sz), *d3 = calloc(1, sz);
        for (size_t i = 0; i < sz; i++) src[i] = (gf)(i * 31 + 7);
        for (int c = 1; c < 256; c++) {
            memset(d0, 0, sz); memset(d1, 0, sz); memset(d2, 0, sz); memset(d3, 0, sz);
            addmul_scalar(d0, src, (gf)c, sz);
            addmul_neon_tbl(d1, src, (gf)c, sz);
            addmul_neon_pmull(d2, src, (gf)c, sz);
            addmul_neon_tbl4(d3, src, (gf)c, sz);
            if (memcmp(d0, d1, sz) || memcmp(d0, d2, sz) || memcmp(d0, d3, sz)) {
                printf("MISMATCH c=%d sz=%zu\n", c, sz); return 1;
            }
        }
        printf("== sz=%zu correctness ok ==\n", sz);
        int reps = sz == 300 ? 20000 : 2000;
        for (size_t ki = 0; ki < 4; ki++) {
            int k = ks[ki];
            double ts_ = bench(addmul_scalar, d0, src, sz, k, reps);
            double tt  = bench(addmul_neon_tbl, d1, src, sz, k, reps);
            double tp  = bench(addmul_neon_pmull, d2, src, sz, k, reps);
            double tt4 = bench(addmul_neon_tbl4, d3, src, sz, k, reps);
            double bytes = (double)reps * k * sz;
            printf("sz=%5zu k=%3d  scalar %7.1f MB/s | tbl %7.1f (%4.2fx) | pmull %7.1f (%4.2fx) | tbl4 %7.1f (%4.2fx)\n",
                   sz, k, bytes/ts_/1e6, bytes/tt/1e6, ts_/tt, bytes/tp/1e6, ts_/tp, bytes/tt4/1e6, ts_/tt4);
        }
        free(src); free(d0); free(d1); free(d2); free(d3);
    }
    return 0;
}
