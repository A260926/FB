/*
 * examples/damage.c - end-to-end demonstration of the damage-aware
 * PDMP3 session.
 *
 * Constructs a deterministic 16-frame MPEG-1 Layer III stream with the
 * task_support frame fixture (real nonzero long-window material, bitrate
 * changes, CRC and SCFSI frames), marks a few main-data byte ranges as
 * unknown, feeds the session with the per-byte known mask, writes native
 * S16 interleaved WAV and prints every affected granule mask together
 * with the recovery position.
 *
 * Usage: ./example [output.wav]
 * Build (via task_support/run.sh target) or:
 *   cc -std=c11 -O2 -I. -Isrc -I task_support examples/damage.c \
 *      .task-build/pdmp3_c.o .task-build/pdmp3_damage_c.o -lm -o example
 *
 * C and the local decoder only; no sound card or external decoder.
 * Public domain.
 */
#include "pdmp3_damage.h"
#include "../task_support/frame_fixture.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

#define EX_N 16u
#define EX_CAP 200000u

static unsigned char ex_mp3[EX_CAP];
static unsigned char ex_known[EX_CAP];

typedef struct { size_t frame; uint8_t mask; } ex_event;

static void ex_mark_bits(unsigned char *known, const fx_map *maps, unsigned n,
                         unsigned long long bit_lo, unsigned long long bit_hi_excl) {
    unsigned long long b, b_lo = bit_lo >> 3, b_hi = (bit_hi_excl - 1) >> 3;
    for (b = b_lo; b <= b_hi; b++) {
        size_t off = fx_tape_to_file(maps, n, b);
        if (off != (size_t)-1 && off < EX_CAP) known[off] = 0;
    }
}

static void ex_write_wav_header(FILE *f, long rate, unsigned ch, size_t data_bytes) {
    unsigned char h[44];
    uint32_t riff = (uint32_t)(36u + data_bytes);
    uint32_t data = (uint32_t)data_bytes;
    uint16_t fmt = 1, ch16 = (uint16_t)ch, bits = 16;
    uint32_t brate = (uint32_t)rate * ch * 2u;
    uint16_t align = (uint16_t)(ch * 2u);
    memset(h, 0, sizeof(h));
    memcpy(h + 0, "RIFF", 4);
    memcpy(h + 4, &riff, 4);
    memcpy(h + 8, "WAVE", 4);
    memcpy(h + 12, "fmt ", 4);
    { uint32_t sz = 16; memcpy(h + 16, &sz, 4); }
    memcpy(h + 20, &fmt, 2);
    memcpy(h + 22, &ch16, 2);
    memcpy(h + 24, &rate, 4);
    memcpy(h + 28, &brate, 4);
    memcpy(h + 32, &align, 2);
    memcpy(h + 34, &bits, 2);
    memcpy(h + 36, "data", 4);
    memcpy(h + 40, &data, 4);
    fwrite(h, 1, sizeof(h), f);
}

static void ex_describe_frame(size_t out_frame, unsigned *phys, unsigned *gran,
                              unsigned *within) {
    *phys = (unsigned)(out_frame / 1152u);
    *gran = (unsigned)((out_frame % 1152u) / 576u);
    *within = (unsigned)(out_frame % 576u);
}

int main(int argc, char **argv) {
    const char *wav_path = (argc > 1) ? argv[1] : "damage.wav";
    fx_spec sp[EX_N];
    fx_map maps[EX_N];
    size_t len;
    pdmp3_damage_session *s;
    FILE *wav;
    int16_t pcm[512 * 2];
    uint8_t sup[512];
    ex_event events[64];
    unsigned nev = 0;
    size_t total_frames = 0;
    unsigned ch = 2;
    long rate = 44100;

    /* ---- construct the sound ------------------------------------------------ */
    for (unsigned i = 0; i < EX_N; i++) {
        fx_spec_default(&sp[i], 2, 0);
        sp[i].rate_index = 0;
        sp[i].channels = 2;
        sp[i].mode = 0;
        sp[i].bitrate_index = (unsigned[]){9, 7, 11, 8}[i % 4];
        sp[i].padding = i & 1u;
        sp[i].crc = (i % 3 == 0);
        sp[i].pairs = 5;
        sp[i].seed = 1000u + i;
        sp[i].global_gain = 232;
        if (i >= 8) {
            /* SCFSI frames: gr1 ch0 reuses gr0 ch0 long group 0, with
             * real 3-bit scalefactor values. */
            sp[i].sfc = 4;
            sp[i].sf_value = 2;
            sp[i].pairs = 6;
            sp[i].seed = 2000u + i;
            sp[i].global_gain = 230;
            sp[i].scfsi[0][0] = 1;
        }
    }
    len = fx_build_sequence(ex_mp3, sizeof(ex_mp3), sp, EX_N, maps);
    if (!len) { fprintf(stderr, "example: fixture build failed\n"); return 1; }
    memset(ex_known, 1, len);

    printf("PDMP3 damage example: %u physical frames, %zu compressed bytes, "
           "%u output frames expected\n", EX_N, len, EX_N * 1152u);

    /* ---- damage plan (markers are per compressed byte) ---------------------- */
    /* D1: isolated Huffman byte of frame 3 / span k=2 (gr1 L). */
    {
        unsigned i = 3, k = 2;
        unsigned long long b = (maps[i].span_bit[k] + maps[i].span_len[k] / 2) >> 3;
        ex_mark_bits(ex_known, maps, EX_N, 8ULL * b, 8ULL * b + 8);
        printf("damage D1: frame %u span k=%u tape byte %llu (Huffman middle)\n",
               i, k, b);
    }
    /* D2: the reused SCFSI source group of frame 10 (gr0 ch0 group 0).
     * Its unknown source propagates suppression into frame 10 gr1 ch0. */
    {
        unsigned i = 10, k0 = 0, g = 0;
        ex_mark_bits(ex_known, maps, EX_N,
                     maps[i].sf_bit[k0][g],
                     maps[i].sf_bit[k0][g] + maps[i].sf_len[k0][g]);
        printf("damage D2: frame %u gr0 ch0 SCFSI group %u scalefactor bits "
               "[%llu,+%u) (propagates to gr1 L)\n",
               i, g, maps[i].sf_bit[k0][g], maps[i].sf_len[k0][g]);
    }
    /* D3: unused ancillary tail of frame 6 -> must not suppress anything. */
    {
        unsigned i = 6;
        unsigned long long a0 = (unsigned long long)maps[i].C + maps[i].S - 8;
        unsigned long long a1 = (unsigned long long)maps[i].C + maps[i].S;
        ex_mark_bits(ex_known, maps, EX_N, 8 * a0, 8 * a1);
        printf("damage D3: frame %u ancillary tail bytes %llu..%llu (ignored)\n",
               i, a0, a1);
    }

    /* ---- session + WAV ------------------------------------------------------ */
    s = pdmp3_damage_new();
    if (!s) { fprintf(stderr, "example: session alloc failed\n"); return 1; }
    {
        size_t off = 0;
        while (off < len) {
            size_t c = len - off;
            int rc;
            if (c > 512) c = 512;
            rc = pdmp3_damage_feed(s, ex_mp3 + off, ex_known + off, c);
            if (rc != PDMP3_DAMAGE_OK) {
                fprintf(stderr, "example: feed rc=%d at %zu\n", rc, off);
                return 2;
            }
            off += c;
        }
    }
    if (pdmp3_damage_finish(s) != PDMP3_DAMAGE_OK) {
        fprintf(stderr, "example: finish failed\n"); return 2;
    }
    if (pdmp3_damage_getformat(s, &rate, &ch) != PDMP3_DAMAGE_OK) {
        fprintf(stderr, "example: format unknown\n"); return 2;
    }
    wav = fopen(wav_path, "wb");
    if (!wav) { fprintf(stderr, "example: cannot open %s\n", wav_path); return 3; }
    ex_write_wav_header(wav, rate, ch, (size_t)EX_N * 1152u * ch * sizeof(int16_t));

    printf("format: %ld Hz, %u channels -> writing %s\n", rate, ch, wav_path);

    {
        uint8_t last_mask = 0xFF;
        for (;;) {
            size_t done = 0;
            int rc = pdmp3_damage_read(s, pcm, sup, 256, &done);
            if (rc == PDMP3_DAMAGE_END) break;
            if (rc != PDMP3_DAMAGE_OK) {
                fprintf(stderr, "example: read rc=%d after %zu frames\n", rc, total_frames);
                fclose(wav);
                pdmp3_damage_delete(s);
                return 4;
            }
            if (done == 0) continue;
            fwrite(pcm, sizeof(int16_t) * ch, done, wav);
            for (size_t i = 0; i < done; i++) {
                size_t gf = total_frames + i;
                if (sup[i] != last_mask && nev < 64) {
                    events[nev].frame = gf;
                    events[nev].mask = sup[i];
                    nev++;
                    last_mask = sup[i];
                }
            }
            total_frames += done;
        }
    }
    fclose(wav);
    pdmp3_damage_delete(s);

    /* ---- report granule masks and recovery positions ------------------------ */
    printf("\nmask transitions (output frame coordinates; each granule is "
           "576 frames):\n");
    for (unsigned e = 0; e < nev; e++) {
        unsigned phys, gran, within;
        ex_describe_frame(events[e].frame, &phys, &gran, &within);
        printf("  frame %6zu -> phys=%2u granule=%u sample=%3u  suppressed=0x%02x"
               "%s%s\n",
               events[e].frame, phys, gran, within, events[e].mask,
               (events[e].mask & 1u) ? " L" : "",
               (events[e].mask & 2u) ? " R" : "");
    }
    printf("\naffected granules and recovery:\n");
    for (unsigned e = 0; e < nev; e++) {
        if (!(events[e].mask & 3u)) continue;
        size_t start = events[e].frame;
        size_t recover = total_frames;
        uint8_t rec_mask = 0;
        for (unsigned j = e + 1; j < nev; j++) {
            if ((events[j].mask & 3u) == 0) { recover = events[j].frame; rec_mask = events[j].mask; break; }
        }
        unsigned p0, g0, w0, p1, g1, w1;
        ex_describe_frame(start, &p0, &g0, &w0);
        ex_describe_frame(recover, &p1, &g1, &w1);
        printf("  suppressed mask=0x%02x from phys frame %u granule %u "
               "(out frame %zu); new spectra resume at phys frame %u "
               "granule %u (out frame %zu, mask=0x%02x). Old overlap/QMF "
               "tail keeps sounding through the cancelled granule.\n",
               events[e].mask, p0, g0, start, p1, g1, recover, rec_mask);
    }
    printf("\nexample done: %zu output frames (expected %u), WAV=%s "
           "(%u bytes header + PCM)\n",
           total_frames, EX_N * 1152u, wav_path, 44u);
    if (total_frames != EX_N * 1152u) {
        fprintf(stderr, "example: frame count mismatch\n");
        return 5;
    }
    return 0;
}
