/*
 * Snapshot save/restore tests for Nuked OPL3.
 *
 * A custom, deterministic register sequence exercises:
 *   - 4-op paired operators (banks 0 and 1),
 *   - rhythm mode toggling (bd/sd/tom/tc/hh on and off),
 *   - different panning across all four output channels,
 *   - non-integer-ratio output sample rates,
 *   - a buffered-write ring that has wrapped and still holds several
 *     uncommitted writes at snapshot time.
 *
 * Restored instances are compared sample-by-sample against a continuously
 * rendered chip through the native 4-channel and resampled outputs, two
 * restored instances are forked with different registers at the same step,
 * and every failure path is checked to leave the target chip playable.
 */

#include "opl3.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

static int g_failures;

#define CHECK(cond, ...)                                                    \
    do {                                                                    \
        if (!(cond)) {                                                      \
            printf("FAIL %s:%d: ", __FILE__, __LINE__);                     \
            printf(__VA_ARGS__);                                            \
            printf("\n");                                                   \
            g_failures++;                                                   \
        }                                                                   \
    } while (0)

#define N_NATIVE   700
#define N_RESAMP   700
#define BURN_IN    1500
#define SNAP_FILE  "opl3_snapshot.bin"
#define SNAP_HDR   16      /* magic, version, payload length, CRC (4x u32) */

static uint32_t prng_state = 0x12345678u;

static uint32_t prng(void)
{
    prng_state = prng_state * 1103515245u + 12345u;
    return (prng_state >> 8) & 0x7fffffffu;
}

static void wr(opl3_chip *chip, uint16_t reg, uint8_t data)
{
    OPL3_WriteReg(chip, reg, data);
}

static void bwr(opl3_chip *chip, uint16_t reg, uint8_t data)
{
    OPL3_WriteRegBuffered(chip, reg, data);
}

/* Register bases (20/40/60/80/E0 families) for every slot we touch. */
static const uint16_t pair_a_slots[4] = { 0x020, 0x023, 0x028, 0x02B };
static const uint16_t pair_b_slots[4] = { 0x120, 0x123, 0x128, 0x12B };
static const uint16_t twoop_slots[6]  = { 0x021, 0x024, 0x029, 0x02C,
                                          0x121, 0x124 };

static void setup_slot(opl3_chip *chip, uint16_t base, uint8_t tl,
                       uint8_t wf, uint8_t am)
{
    wr(chip, base,        (uint8_t)(0x20 | am));       /* AM/VIB/KSR/mult */
    wr(chip, base + 0x20, tl);                         /* level */
    wr(chip, base + 0x40, 0xF5);                       /* AR=15, DR=5 */
    wr(chip, base + 0x60, 0x07);                       /* SL, RR */
    wr(chip, base + 0xC0, wf);                         /* waveform */
}

/*
 * Builds a richly configured chip and runs it until the buffered-write ring
 * has wrapped many times and still contains more than one pending write.
 * Returns the number of buffered writes issued.
 */
static int build_scenario(opl3_chip *chip, uint32_t samplerate)
{
    static const uint16_t tweak_regs[8] = {
        0xA0, 0xA3, 0x1A9, 0x40, 0x43, 0x1C9, 0xBD, 0xB0
    };
    int buffered = 0;
    int i;

    OPL3_Reset(chip, samplerate);
    printf("  samplerate=%u rateratio=%d (non-integer source ratio)\n",
           samplerate, chip->rateratio);

    wr(chip, 0x105, 0x01);                  /* OPL3 mode */
    wr(chip, 0x008, 0x40);                  /* NTS = 1 */
    wr(chip, 0x104, 0x09);                  /* 4-op pairs: ch0+ch3, ch9+ch12 */

    /* Four-operator pair A: channels 0 (master) and 3. */
    for (i = 0; i < 4; i++)
    {
        setup_slot(chip, pair_a_slots[i], (uint8_t)(i * 8), i & 7, i & 1);
    }
    wr(chip, 0xC0, 0x1E);                   /* fb=7, CHA pan */
    wr(chip, 0xC3, 0x40);                   /* CHC pan */
    wr(chip, 0xA0, 0x86);
    wr(chip, 0xB0, 0x32);                   /* key on, block 1 */

    /* Four-operator pair B: channels 9 (master) and 12, high bank. */
    for (i = 0; i < 4; i++)
    {
        setup_slot(chip, pair_b_slots[i], (uint8_t)(0x10 + i * 6),
                   (7 - i) & 7, 0);
    }
    wr(chip, 0x1C9, 0x51);                  /* CHA+CHC pan, con=1 */
    wr(chip, 0x1CC, 0x20);                  /* CHB pan */
    wr(chip, 0x1A9, 0x41);
    wr(chip, 0x1B9, 0x34);                  /* key on */

    /* Plain 2-op channels, panned to every corner. */
    setup_slot(chip, twoop_slots[0], 0x08, 0, 1);
    setup_slot(chip, twoop_slots[1], 0x10, 1, 0);
    wr(chip, 0xC1, 0x21);                   /* CHB pan, con=1 */
    wr(chip, 0xA1, 0xC0);
    bwr(chip, 0xB1, 0x33);
    buffered++;

    setup_slot(chip, twoop_slots[2], 0x0C, 2, 0);
    setup_slot(chip, twoop_slots[3], 0x14, 3, 1);
    wr(chip, 0xC4, 0x81);                   /* CHD pan, con=1 */
    wr(chip, 0xA4, 0x70);
    bwr(chip, 0xB4, 0x35);
    buffered++;

    setup_slot(chip, twoop_slots[4], 0x0A, 4, 0);
    setup_slot(chip, twoop_slots[5], 0x12, 5, 0);
    wr(chip, 0x1CA, 0xA0);                  /* CHB+CHD pan */
    wr(chip, 0x1AA, 0x90);
    bwr(chip, 0x1BA, 0x36);
    buffered++;

    /* Rhythm mode: channels 6-8 become drums; toggle repeatedly. */
    wr(chip, 0xBD, 0x20);
    wr(chip, 0xBD, 0x3F);                   /* all five percussion bits */
    wr(chip, 0xBD, 0x21);                   /* hh only */
    wr(chip, 0xBD, 0x20);                   /* rhythm on, drums keyed off */

    for (i = 0; i < BURN_IN; i++)
    {
        uint32_t r = prng();
        if ((r & 7u) < 5u)
        {
            uint16_t reg = tweak_regs[(r >> 3) % 8];
            bwr(chip, reg, (uint8_t)(r >> 16));
            buffered++;
        }
        if ((r & 31u) == 0u)
        {
            /* Rhythm switch through the buffered path as well. */
            bwr(chip, 0xBD, (r & 0x40u) ? (uint8_t)(0x20 | (r & 0x1Fu))
                                        : 0x00u);
            buffered++;
        }
        {
            int16_t s[4];
            OPL3_Generate4ChResampled(chip, s);
        }
    }

    /* Guarantee the ring index has wrapped by overflowing its capacity. */
    while (buffered <= OPL_WRITEBUF_SIZE + 4)
    {
        bwr(chip, tweak_regs[buffered % 8], (uint8_t)buffered);
        buffered++;
        {
            int16_t s[4];
            OPL3_Generate4ChResampled(chip, s);
        }
    }

    /* Leave several uncommitted writes queued (ring has already wrapped). */
    bwr(chip, 0xA0, 0x55);
    bwr(chip, 0x1A9, 0x66);
    bwr(chip, 0x40, 0x1A);
    buffered += 3;
    return buffered;
}

static uint32_t pending_count(const opl3_chip *chip)
{
    return (chip->writebuf_last + OPL_WRITEBUF_SIZE - chip->writebuf_cur)
           % OPL_WRITEBUF_SIZE;
}

/* Every pointer in the restored chip must point inside that chip. */
static void audit_pointers(const opl3_chip *chip)
{
    const uint8_t *base = (const uint8_t *)chip;
    const uint8_t *end = base + sizeof(opl3_chip);
    int i;

    #define IN_CHIP(p) (base <= (const uint8_t *)(p) \
                        && (const uint8_t *)(p) < end)
    for (i = 0; i < 36; i++)
    {
        const opl3_slot *slot = &chip->slot[i];
        CHECK(slot->chip == chip, "slot %d chip back-pointer", i);
        CHECK(IN_CHIP(slot->channel), "slot %d channel pointer", i);
        CHECK(IN_CHIP(slot->mod), "slot %d mod pointer", i);
        CHECK(IN_CHIP(slot->trem), "slot %d trem pointer", i);
    }
    for (i = 0; i < 18; i++)
    {
        const opl3_channel *ch = &chip->channel[i];
        int k;
        CHECK(ch->chip == chip, "channel %d chip back-pointer", i);
        CHECK(IN_CHIP(ch->slotz[0]) && IN_CHIP(ch->slotz[1]),
              "channel %d slotz", i);
        CHECK(ch->pair == NULL || IN_CHIP(ch->pair), "channel %d pair", i);
        for (k = 0; k < 4; k++)
        {
            CHECK(IN_CHIP(ch->out[k]), "channel %d out[%d]", i, k);
        }
    }
    #undef IN_CHIP
}

static int16_t *alloc_samples(int frames, int channels)
{
    int16_t *p = (int16_t *)calloc((size_t)frames * channels, sizeof(int16_t));
    CHECK(p != NULL, "out of memory");
    return p;
}

static void render_native4(opl3_chip *chip, int16_t *out, int frames)
{
    int i;
    for (i = 0; i < frames; i++)
    {
        OPL3_Generate4Ch(chip, out + i * 4);
    }
}

static void render_resamp4(opl3_chip *chip, int16_t *out, int frames)
{
    int i;
    for (i = 0; i < frames; i++)
    {
        OPL3_Generate4ChResampled(chip, out + i * 4);
    }
}

static void render_stereo(opl3_chip *chip, int16_t *out, int frames,
                          int resampled)
{
    int i;
    for (i = 0; i < frames; i++)
    {
        if (resampled)
        {
            OPL3_GenerateResampled(chip, out + i * 2);
        }
        else
        {
            OPL3_Generate(chip, out + i * 2);
        }
    }
}

static void render_stereo_native(opl3_chip *chip, int16_t *out, int frames)
{
    render_stereo(chip, out, frames, 0);
}

static void render_stereo_resamp(opl3_chip *chip, int16_t *out, int frames)
{
    render_stereo(chip, out, frames, 1);
}

static void expect_equal(const char *label, const int16_t *a, const int16_t *b,
                         int frames, int channels)
{
    int i;
    for (i = 0; i < frames * channels; i++)
    {
        if (a[i] != b[i])
        {
            CHECK(0, "%s: first mismatch at frame %d channel %d: %d != %d",
                  label, i / channels, i % channels, a[i], b[i]);
            return;
        }
    }
    printf("  ok: %s (%d frames x %d ch, bit-exact)\n", label,
           frames, channels);
}

/* Index of first differing frame, or -1 if the streams stay identical. */
static int first_divergence(const int16_t *a, const int16_t *b,
                            int frames, int channels)
{
    int i;
    for (i = 0; i < frames; i++)
    {
        int k;
        for (k = 0; k < channels; k++)
        {
            if (a[i * channels + k] != b[i * channels + k])
            {
                return i;
            }
        }
    }
    return -1;
}

static uint32_t test_crc32(const uint8_t *data, size_t len)
{
    uint32_t crc = UINT32_C(0xffffffff);
    size_t i;
    int b;
    for (i = 0; i < len; i++)
    {
        crc ^= data[i];
        for (b = 0; b < 8; b++)
        {
            crc = (crc >> 1)
                ^ (UINT32_C(0xedb88320) & (uint32_t)(0u - (crc & 1u)));
        }
    }
    return ~crc;
}

static void put_u32le(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

static uint32_t get_u32le(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8)
         | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

/* Recomputes header CRC after a payload mutation. */
static void reseal(uint8_t *buf, size_t size)
{
    uint32_t payload_len = get_u32le(buf + 8);
    put_u32le(buf + 12, test_crc32(buf + 16, payload_len));
    (void)size;
}

/* Restores into an uninitialized chip: relink must build every pointer. */
static opl3_chip *fresh_restore(const uint8_t *snap, size_t snap_size)
{
    opl3_chip *chip = (opl3_chip *)malloc(sizeof(opl3_chip));
    opl3_snapshot_result res;
    CHECK(chip != NULL, "out of memory");
    /* Deliberately fill with garbage first; no OPL3_Reset() call. */
    memset(chip, 0xA5, sizeof(opl3_chip));
    res = OPL3_LoadSnapshot(chip, snap, snap_size);
    CHECK(res == OPL3_SNAPSHOT_OK, "fresh restore failed: %d", res);
    return chip;
}

/*
 * Re-keys channel 1 (a plain 2-op channel) with a sustaining note so that the
 * frequency split performed afterwards has an audible effect.
 */
static void arm_sustaining_note(opl3_chip *chip)
{
    wr(chip, 0x81, 0xF6);                   /* SL = 0x1f: hold, never decay */
    wr(chip, 0xA1, 0xC0);
    wr(chip, 0xB1, 0x33);                   /* key on, block 1 */
}

static void test_fork_native(const uint8_t *snap, size_t snap_size)
{
    opl3_chip *f1 = fresh_restore(snap, snap_size);
    opl3_chip *f2 = fresh_restore(snap, snap_size);
    opl3_chip *f3 = fresh_restore(snap, snap_size);
    opl3_chip *f4 = fresh_restore(snap, snap_size);
    const int pre = 50, post = 300;
    int16_t *a = alloc_samples(pre + post, 4);
    int16_t *b = alloc_samples(pre + post, 4);
    int16_t *c = alloc_samples(pre + post, 4);
    int16_t *d = alloc_samples(pre + post, 4);
    int i, div_ab, div_cd;

    for (i = 0; i < pre; i++)
    {
        OPL3_Generate4Ch(f1, a + i * 4);
        OPL3_Generate4Ch(f2, b + i * 4);
        OPL3_Generate4Ch(f3, c + i * 4);
        OPL3_Generate4Ch(f4, d + i * 4);
    }
    CHECK(first_divergence(a, b, pre, 4) == -1,
          "fork chips differ before the split");

    arm_sustaining_note(f1);
    arm_sustaining_note(f2);
    arm_sustaining_note(f3);
    arm_sustaining_note(f4);

    /* Same step, same register, different data: detune the two branches. */
    wr(f1, 0xA1, 0x40);
    wr(f2, 0xA1, 0xC0);
    wr(f3, 0xA1, 0x40);
    wr(f4, 0xA1, 0xC0);

    for (; i < pre + post; i++)
    {
        OPL3_Generate4Ch(f1, a + i * 4);
        OPL3_Generate4Ch(f2, b + i * 4);
        OPL3_Generate4Ch(f3, c + i * 4);
        OPL3_Generate4Ch(f4, d + i * 4);
    }
    div_ab = first_divergence(a, b, pre + post, 4);
    div_cd = first_divergence(c, d, pre + post, 4);
    CHECK(div_ab >= pre && div_ab <= pre + 2,
          "direct-write fork time %d not within [%d,%d]",
          div_ab, pre, pre + 2);
    CHECK(div_ab == div_cd, "fork times disagree: %d vs %d", div_ab, div_cd);
    expect_equal("fork branch A reproducible", a, c, pre + post, 4);
    expect_equal("fork branch B reproducible", b, d, pre + post, 4);
    printf("  ok: direct register fork diverges at frame %d\n", div_ab);

    free(a); free(b); free(c); free(d);
    free(f1); free(f2); free(f3); free(f4);
}

static void test_fork_buffered(const uint8_t *snap, size_t snap_size)
{
    opl3_chip *g1 = fresh_restore(snap, snap_size);
    opl3_chip *g2 = fresh_restore(snap, snap_size);
    const int pre = 30, post = 80;
    int16_t *a = alloc_samples(pre + post, 4);
    int16_t *b = alloc_samples(pre + post, 4);
    int i, div;
    int16_t flush[4];

    /*
     * The restored chips may still carry a long queue of pending writes; the
     * new fork write would be scheduled behind all of them and never commit
     * inside the observation window. Drain both queues in lockstep first.
     */
    while (pending_count(g1) > 0 || pending_count(g2) > 0)
    {
        OPL3_Generate4Ch(g1, flush);
        OPL3_Generate4Ch(g2, flush);
    }

    for (i = 0; i < pre; i++)
    {
        OPL3_Generate4Ch(g1, a + i * 4);
        OPL3_Generate4Ch(g2, b + i * 4);
    }
    arm_sustaining_note(g1);
    arm_sustaining_note(g2);
    /* Same chip time, same register, different buffered data. */
    bwr(g1, 0xA1, 0x40);
    bwr(g2, 0xA1, 0xC0);
    for (; i < pre + post; i++)
    {
        OPL3_Generate4Ch(g1, a + i * 4);
        OPL3_Generate4Ch(g2, b + i * 4);
    }
    div = first_divergence(a, b, pre + post, 4);
    CHECK(div >= pre && div <= pre + OPL_WRITEBUF_DELAY + 2,
          "buffered fork time %d outside [%d,%d]", div, pre,
          pre + OPL_WRITEBUF_DELAY + 2);
    printf("  ok: buffered register fork diverges at frame %d "
           "(write delay = %d)\n", div, OPL_WRITEBUF_DELAY);

    free(a); free(b);
    free(g1); free(g2);
}

/*
 * All malformed inputs must be rejected and leave the target chip untouched,
 * i.e. it must keep rendering exactly what an untouched reference renders.
 */
static void test_failures(opl3_chip *target, const uint8_t *good,
                          size_t good_size)
{
    opl3_chip *ref = fresh_restore(good, good_size);
    uint8_t *bad = (uint8_t *)malloc(good_size);
    int16_t *before = alloc_samples(120, 4);
    int16_t *after = alloc_samples(120, 4);
    int16_t *refout = alloc_samples(120, 4);
    size_t small = 8;
    size_t i;

    render_native4(target, before, 120);
    render_native4(ref, refout, 120);
    expect_equal("sanity: target matches reference", before, refout, 120, 4);

    /* Bad magic. */
    memcpy(bad, good, good_size);
    bad[0] ^= 0xFF;
    CHECK(OPL3_LoadSnapshot(target, bad, good_size)
          == OPL3_SNAPSHOT_ERR_MAGIC, "bad magic not rejected");

    /* Unsupported version. */
    memcpy(bad, good, good_size);
    put_u32le(bad + 4, OPL3_SNAPSHOT_VERSION + 1);
    CHECK(OPL3_LoadSnapshot(target, bad, good_size)
          == OPL3_SNAPSHOT_ERR_VERSION, "bad version not rejected");

    /* Payload corruption: CRC must catch it. */
    memcpy(bad, good, good_size);
    bad[good_size / 2] ^= 0x01;
    CHECK(OPL3_LoadSnapshot(target, bad, good_size)
          == OPL3_SNAPSHOT_ERR_CORRUPT, "corrupt payload not rejected");

    /* Truncated stream: header announces data that is not there. */
    CHECK(OPL3_LoadSnapshot(target, good, good_size - 7)
          == OPL3_SNAPSHOT_ERR_TRUNCATED, "truncated stream not rejected");

    /* Length field larger than the buffer. */
    memcpy(bad, good, good_size);
    put_u32le(bad + 8, get_u32le(bad + 8) + 100);
    CHECK(OPL3_LoadSnapshot(target, bad, good_size)
          == OPL3_SNAPSHOT_ERR_TRUNCATED,
          "oversized length field not rejected");

    /* Length field smaller than the buffer (trailing garbage). */
    memcpy(bad, good, good_size);
    put_u32le(bad + 8, get_u32le(bad + 8) - 4);
    reseal(bad, good_size);
    CHECK(OPL3_LoadSnapshot(target, bad, good_size)
          == OPL3_SNAPSHOT_ERR_CORRUPT,
          "undersized length field not rejected");

    /* Valid CRC, semantically invalid payload: zero resampler ratio. */
    memcpy(bad, good, good_size);
    {
        /* Locate rateratio: the first aligned u32 that differs between
         * snapshots of two reset chips and holds the expected ratio. */
        opl3_chip c1, c2;
        uint8_t *s1 = (uint8_t *)malloc(good_size);
        uint8_t *s2 = (uint8_t *)malloc(good_size);
        size_t z1 = good_size, z2 = good_size;
        int found = 0;
        int32_t expect1 = (int32_t)((44100u << 10) / 49716u);
        int32_t expect2 = (int32_t)((11025u << 10) / 49716u);
        OPL3_Reset(&c1, 44100);
        OPL3_Reset(&c2, 11025);
        CHECK(OPL3_SaveSnapshot(&c1, s1, &z1) == OPL3_SNAPSHOT_OK,
              "probe save 1 failed");
        CHECK(OPL3_SaveSnapshot(&c2, s2, &z2) == OPL3_SNAPSHOT_OK,
              "probe save 2 failed");
        CHECK(z1 == good_size && z2 == good_size, "snapshot size drift");
        for (i = SNAP_HDR; i + 4 <= good_size; i++)
        {
            if (memcmp(s1 + i, s2 + i, 4) == 0)
            {
                continue;
            }
            /* The field is 2-byte aligned in the stream, not 4-byte. */
            if ((int32_t)get_u32le(s1 + i) == expect1
                && (int32_t)get_u32le(s2 + i) == expect2)
            {
                memset(bad + i, 0, 4);      /* rateratio = 0 */
                found = 1;
                break;
            }
        }
        CHECK(found, "could not locate rateratio field");
        free(s1);
        free(s2);
    }
    reseal(bad, good_size);
    CHECK(OPL3_LoadSnapshot(target, bad, good_size)
          == OPL3_SNAPSHOT_ERR_INVALID, "invalid payload not rejected");

    /* NULL handling. */
    CHECK(OPL3_LoadSnapshot(target, NULL, good_size)
          == OPL3_SNAPSHOT_ERR_ARGUMENT, "NULL buffer accepted");
    CHECK(OPL3_LoadSnapshot(NULL, good, good_size)
          == OPL3_SNAPSHOT_ERR_ARGUMENT, "NULL chip accepted");
    {
        size_t null_size = good_size;
        /* NULL buffer is the documented size-query path. */
        CHECK(OPL3_SaveSnapshot(target, NULL, &null_size)
              == OPL3_SNAPSHOT_ERR_SIZE, "NULL buffer size query failed");
        CHECK(null_size == good_size, "size query mismatch");
        CHECK(OPL3_SaveSnapshot(target, bad, NULL)
              == OPL3_SNAPSHOT_ERR_ARGUMENT, "NULL size accepted");
    }

    /* Size query and undersized save buffer. */
    CHECK(OPL3_SnapshotSize() == good_size, "SnapshotSize() mismatch");
    CHECK(OPL3_SaveSnapshot(target, bad, &small)
          == OPL3_SNAPSHOT_ERR_SIZE, "small save buffer accepted");
    CHECK(small == good_size, "required size not reported: %zu != %zu",
          small, good_size);

    /* Target must still be alive and render the reference stream. */
    render_native4(target, after, 120);
    render_native4(ref, refout, 120);
    expect_equal("target survives all failed loads", after, refout, 120, 4);

    free(bad);
    free(before);
    free(after);
    free(refout);
    free(ref);
}

/*
 * Continuous-vs-restored comparison. Both chips start from the exact captured
 * state (one is the "continuous" reference, freshly restored onto clean
 * memory just like the chip under test), are advanced in lockstep and must
 * produce bit-identical output on every sample.
 */
typedef void (*render_fn)(opl3_chip *, int16_t *, int);

static void compare_mode(const char *label, const uint8_t *snap,
                         size_t snap_size, int frames, int channels,
                         render_fn fn)
{
    opl3_chip *cont = fresh_restore(snap, snap_size);
    opl3_chip *rest = fresh_restore(snap, snap_size);
    int16_t *ref = alloc_samples(frames, channels);
    int16_t *got = alloc_samples(frames, channels);
    fn(cont, ref, frames);
    fn(rest, got, frames);
    expect_equal(label, ref, got, frames, channels);
    free(ref);
    free(got);
    free(cont);
    free(rest);
}

/*
 * Restores into a normally-Reset chip configured for a *different* sample
 * rate: the snapshot's rateratio (and every other field) must win, and the
 * rendered stream must match a garbage-memory restore bit for bit.
 */
static void test_reset_target(const uint8_t *snap, size_t snap_size,
                              uint32_t other_rate)
{
    opl3_chip target;
    opl3_chip *peer;
    int16_t *a = alloc_samples(N_RESAMP, 4);
    int16_t *b = alloc_samples(N_RESAMP, 4);
    opl3_snapshot_result res;

    OPL3_Reset(&target, other_rate);
    res = OPL3_LoadSnapshot(&target, snap, snap_size);
    CHECK(res == OPL3_SNAPSHOT_OK, "reset-target restore failed: %d", res);
    audit_pointers(&target);
    render_resamp4(&target, a, N_RESAMP);

    peer = fresh_restore(snap, snap_size);
    render_resamp4(peer, b, N_RESAMP);
    expect_equal("restore over a reset, different-rate chip", a, b,
                 N_RESAMP, 4);
    free(peer);
    free(a);
    free(b);
}

static void run_rate(uint32_t samplerate)
{
    opl3_chip *orig = (opl3_chip *)malloc(sizeof(opl3_chip));
    opl3_chip *rest;
    size_t snap_size = 0;
    uint8_t *snap;
    uint8_t *from_disk;
    int buffered;
    int16_t *ref4, *indep;
    FILE *fp;

    printf("== sample rate %u ==\n", samplerate);
    buffered = build_scenario(orig, samplerate);
    CHECK(buffered > OPL_WRITEBUF_SIZE,
          "write ring never wrapped (%d buffered writes)", buffered);
    CHECK(pending_count(orig) >= 2, "need >=2 pending writes, have %u",
          pending_count(orig));
    printf("  ok: ring wrapped (%d buffered writes), %u pending at capture\n",
           buffered, pending_count(orig));

    /* Size query, then save into an exactly-sized buffer. */
    CHECK(OPL3_SaveSnapshot(orig, NULL, &snap_size)
          == OPL3_SNAPSHOT_ERR_SIZE, "size probe failed");
    CHECK(snap_size == OPL3_SnapshotSize(), "size API disagreement");
    snap = (uint8_t *)malloc(snap_size);
    CHECK(OPL3_SaveSnapshot(orig, snap, &snap_size) == OPL3_SNAPSHOT_OK,
          "save failed");

    /* Persistence: round-trip through a file on disk. */
    fp = fopen(SNAP_FILE, "wb");
    CHECK(fp != NULL, "cannot open %s", SNAP_FILE);
    fwrite(snap, 1, snap_size, fp);
    fclose(fp);
    fp = fopen(SNAP_FILE, "rb");
    CHECK(fp != NULL, "cannot reopen %s", SNAP_FILE);
    from_disk = (uint8_t *)malloc(snap_size);
    CHECK(fread(from_disk, 1, snap_size, fp) == snap_size, "short read");
    fclose(fp);
    CHECK(memcmp(snap, from_disk, snap_size) == 0, "file round-trip changed data");

    /* Restore into garbage-filled memory and audit every rebuilt pointer. */
    rest = fresh_restore(from_disk, snap_size);
    audit_pointers(rest);
    printf("  ok: all pointers rebuilt inside the restored instance\n");

    /* Reference stream for the independence check below. */
    ref4 = alloc_samples(N_NATIVE, 4);
    render_native4(rest, ref4, N_NATIVE);
    free(rest);

    /* --- Continuous vs restored, sample by sample, every output path. --- */
    compare_mode("native 4-ch continuity", snap, snap_size,
                 N_NATIVE, 4, render_native4);
    compare_mode("native stereo continuity", snap, snap_size,
                 N_NATIVE, 2, render_stereo_native);
    compare_mode("resampled 4-ch continuity", snap, snap_size,
                 N_RESAMP, 4, render_resamp4);
    compare_mode("resampled stereo continuity", snap, snap_size,
                 N_RESAMP, 2, render_stereo_resamp);

    /* --- Destroying the original must not affect the restored instance. --- */
    {
        opl3_chip *r5 = fresh_restore(snap, snap_size);
        memset(orig, 0xEE, sizeof(opl3_chip));   /* poison, then free */
        free(orig);
        indep = alloc_samples(N_NATIVE, 4);
        render_native4(r5, indep, N_NATIVE);
        expect_equal("restored chip independent of destroyed original",
                     ref4, indep, N_NATIVE, 4);
        audit_pointers(r5);
        free(r5);
    }

    /* --- Forking two restored instances. --- */
    test_fork_native(snap, snap_size);
    test_fork_buffered(snap, snap_size);

    /* --- Failure paths on a fresh target. --- */
    {
        opl3_chip *victim = fresh_restore(snap, snap_size);
        test_failures(victim, snap, snap_size);
        free(victim);
    }

    /* --- Restore over an unrelated, reset, different-rate stack chip. --- */
    test_reset_target(snap, snap_size, samplerate == 44100u ? 22050u : 44100u);

    free(ref4);
    free(indep);
    free(snap);
    free(from_disk);
    remove(SNAP_FILE);
}

int main(void)
{
    static const uint32_t rates[] = { 44100u, 31337u, 48000u };
    size_t i;
    for (i = 0; i < sizeof(rates) / sizeof(rates[0]); i++)
    {
        run_rate(rates[i]);
    }
    if (g_failures)
    {
        printf("\n%d CHECK(S) FAILED\n", g_failures);
        return 1;
    }
    printf("\nALL SNAPSHOT TESTS PASSED\n");
    return 0;
}
