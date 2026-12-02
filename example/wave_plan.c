/*
 * Verification program for the optional waveout splitting plan.
 *
 * It exercises only the waveout API and libc: fixed short PCM batches are
 * written to ordinary local files, the resulting WAV files are read back and
 * their headers, target masks, frame counts and individual sample values are
 * checked. The legacy multi-channel and per-native-speaker mono interfaces
 * are covered as well.
 *
 * Usage: wave_plan <scratch-directory>
 */

#include "dca_waveout.h"
#include <assert.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define BIT(spk) DCADEC_SPKR_BIT(DCADEC_SPKR_##spk)

/* RIFF chunk identifiers, kept local so the test only uses the public API. */
#define CHUNK_fmt   0x20746d66u
#define CHUNK_data  0x61746164u

static void fail(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    fputc('\n', stderr);
    abort();
}

static uint16_t rd16(const uint8_t *p)
{
    return (uint16_t)(p[0] | (p[1] << 8));
}

static uint32_t rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

struct wav_info {
    int     format_tag;
    int     channels;
    int     sample_rate;
    int     bits;
    int     block_align;
    int     channel_mask;   ///< -1 for classic PCM headers without a mask
    long    frames;
    long    data_off;
};

static void wav_read(const char *path, struct wav_info *w)
{
    FILE *f = fopen(path, "rb");
    if (!f)
        fail("cannot open %s", path);

    uint8_t hdr[12];
    if (fread(hdr, 1, 12, f) != 12 || memcmp(hdr, "RIFF", 4) ||
        memcmp(hdr + 8, "WAVE", 4))
        fail("%s: not a RIFF/WAVE file", path);

    memset(w, 0, sizeof(*w));
    w->channel_mask = -1;

    for (;;) {
        uint8_t chunk[8];
        if (fread(chunk, 1, 8, f) != 8)
            fail("%s: truncated chunk list", path);
        uint32_t id = rd32(chunk);
        uint32_t size = rd32(chunk + 4);
        long payload = ftell(f);

        if (id == CHUNK_fmt) {
            uint8_t fmt[40];
            if (size < 16 || size > sizeof(fmt) || fread(fmt, 1, size, f) != size)
                fail("%s: bad fmt chunk", path);
            w->format_tag = rd16(fmt);
            w->channels = rd16(fmt + 2);
            w->sample_rate = (int)rd32(fmt + 4);
            w->block_align = rd16(fmt + 12);
            w->bits = rd16(fmt + 14);
            if (w->format_tag == 0xfffe && size >= 24)
                w->channel_mask = (int)rd32(fmt + 20);
        } else if (id == CHUNK_data) {
            w->data_off = payload;
            w->frames = (long)(size / (uint32_t)w->block_align);
        }

        if (fseek(f, payload + (long)((size + 1) & ~1u), SEEK_SET))
            fail("%s: chunk seek failed", path);
        if (id == CHUNK_data)
            break;
    }

    fclose(f);
}

static int wav_sample16(const char *path, long data_off, long index)
{
    FILE *f = fopen(path, "rb");
    if (!f)
        fail("cannot open %s", path);
    if (fseek(f, data_off + index * 2, SEEK_SET))
        fail("%s: seek failed", path);
    uint8_t b[2];
    if (fread(b, 1, 2, f) != 2)
        fail("%s: short sample read", path);
    fclose(f);
    return (int16_t)rd16(b);
}

static void path_join(char *dst, size_t n, const char *dir, const char *name)
{
    if (snprintf(dst, n, "%s/%s", dir, name) >= (int)n)
        fail("path too long");
}

int main(int argc, char **argv)
{
    assert(argc == 2);
    const char *dir = argv[1];
    char path[1024];

    /* -------------------------------------------------------------- */
    /* Legacy multi-channel interface still works (example/wave.c)    */
    /* -------------------------------------------------------------- */
    path_join(path, sizeof path, dir, "legacy_multi.wav");
    struct dcadec_waveout *legacy = dcadec_waveout_open(path, 0);
    assert(legacy);
    int left[] = { 100, 200, 300 }, right[] = { -100, -200, -300 };
    int *pcm2[] = { left, right };
    assert(dcadec_waveout_write(legacy, pcm2, 3, 3, 48000, 16) == 0);
    dcadec_waveout_close(legacy);

    struct wav_info w;
    wav_read(path, &w);
    assert(w.format_tag == 0xfffe && w.channels == 2);
    assert(w.sample_rate == 48000 && w.bits == 16 && w.block_align == 4);
    assert(w.channel_mask == 3 && w.frames == 3);
    assert(wav_sample16(path, w.data_off, 0) == 100);
    assert(wav_sample16(path, w.data_off, 1) == -100);
    assert(wav_sample16(path, w.data_off, 4) == 300);
    assert(wav_sample16(path, w.data_off, 5) == -300);
    puts("legacy multi-channel: header/mask/frames/signed-lr ok");

    /* -------------------------------------------------------------- */
    /* Legacy per-native-speaker mono interface still works           */
    /* -------------------------------------------------------------- */
    char pattern[1024];
    path_join(pattern, sizeof pattern, dir, "mono_%s.wav");
    struct dcadec_waveout *mono = dcadec_waveout_open(pattern,
                                                      DCADEC_WAVEOUT_FLAG_MONO);
    assert(mono);
    int m_c[] = { 11 }, m_l[] = { 22 }, m_r[] = { -33 };
    int *pcm3[] = { m_c, m_l, m_r };
    assert(dcadec_waveout_write(mono, pcm3, 1,
                                BIT(C) | BIT(L) | BIT(R), 48000, 16) == 0);
    dcadec_waveout_close(mono);

    path_join(path, sizeof path, dir, "mono_C.wav");
    wav_read(path, &w);
    assert(w.format_tag == 1 && w.channels == 1 && w.frames == 1);
    assert(wav_sample16(path, w.data_off, 0) == 11);
    path_join(path, sizeof path, dir, "mono_R.wav");
    wav_read(path, &w);
    assert(w.format_tag == 1 && w.channels == 1);
    assert(wav_sample16(path, w.data_off, 0) == -33);
    puts("legacy native mono: per-speaker files and signs ok");

    /* -------------------------------------------------------------- */
    /* Splitting plan: Ls/Rs ambient stereo + C dialogue mono, with   */
    /* Ls additionally reused by a mono surround stem.                */
    /* -------------------------------------------------------------- */
    char ambient_path[1024], dialog_path[1024], lsm_path[1024];
    path_join(ambient_path, sizeof ambient_path, dir, "ambient.wav");
    path_join(dialog_path, sizeof dialog_path, dir, "dialogue.wav");
    path_join(lsm_path, sizeof lsm_path, dir, "surround_ls.wav");

    int ambient_spk[] = { BIT(Ls), BIT(Rs) };
    int dialog_spk[] = { BIT(C) };
    int ls_spk[] = { BIT(Ls) };
    struct dcadec_waveout_plan plan[] = {
        { ambient_path, BIT(Ls) | BIT(Rs), 2, ambient_spk },
        { dialog_path,  BIT(C),            1, dialog_spk  },
        { lsm_path,     BIT(Ls),           1, ls_spk      },
    };
    struct dcadec_waveout *stem =
        dcadec_waveout_open_plan(plan, 3, DCADEC_WAVEOUT_FLAG_CLIP);
    assert(stem);
    assert(dcadec_waveout_failed_track(stem) == -1);

    /* First batch: native mask C|Ls|Rs, planes in native mask order. */
    int b1_c[]  = { 1000, 1001, 1002 };
    int b1_ls[] = { 200, 210, 220 };
    int b1_rs[] = { -200, -210, -220 };
    int *batch1[] = { b1_c, b1_ls, b1_rs };
    int mask1 = BIT(C) | BIT(Ls) | BIT(Rs);
    assert(dcadec_waveout_write(stem, batch1, 3, mask1, 48000, 16) == 0);

    /* Rejected batches: the first batch committed 3 frames to each track.
     * The final frame counts checked after close must still be 5 (3 + 2),
     * proving none of the rejected requests below appended a frame. */
    const long frames_after_first = 3;

    /* Missing required source speaker (Ls and Rs absent from this mask). */
    int only_c[] = { 9000 };
    int *bad_mask_pcm[] = { only_c };
    assert(dcadec_waveout_write(stem, bad_mask_pcm, 1, BIT(C), 48000, 16)
           == -DCADEC_EINVAL);

    /* Sample rate outside the supported range is rejected up front. */
    assert(dcadec_waveout_write(stem, batch1, 3, mask1, 4000, 16)
           == -DCADEC_EINVAL);
    /* A changed sample rate after the first batch is rejected as well. */
    assert(dcadec_waveout_write(stem, batch1, 3, mask1, 44100, 16)
           == -DCADEC_EOUTCHG);
    /* A changed bit depth is rejected as well. */
    assert(dcadec_waveout_write(stem, batch1, 3, mask1, 48000, 24)
           == -DCADEC_EOUTCHG);

    /* Out-of-range sample without clipping fails the whole batch and never
     * opens any file, since all validation runs before the first fopen(). */
    char strict_ambient[1024], strict_dialog[1024], strict_ls[1024];
    path_join(strict_ambient, sizeof strict_ambient, dir, "strict_ambient.wav");
    path_join(strict_dialog, sizeof strict_dialog, dir, "strict_dialog.wav");
    path_join(strict_ls, sizeof strict_ls, dir, "strict_surround_ls.wav");
    struct dcadec_waveout_plan strict_plan[] = {
        { strict_ambient, BIT(Ls) | BIT(Rs), 2, ambient_spk },
        { strict_dialog,  BIT(C),            1, dialog_spk  },
        { strict_ls,      BIT(Ls),           1, ls_spk      },
    };
    struct dcadec_waveout *strict =
        dcadec_waveout_open_plan(strict_plan, 3, 0);
    assert(strict);
    int ov_c[] = { 40000 }, ov_ls[] = { 1 }, ov_rs[] = { -1 };
    int *ov_pcm[] = { ov_c, ov_ls, ov_rs };
    assert(dcadec_waveout_write(strict, ov_pcm, 1, mask1, 48000, 16)
           == -DCADEC_EOVERFLOW);
    /* No planned file was created: validation happens before any fopen(). */
    FILE *probe = fopen(strict_ambient, "rb");
    assert(!probe);
    probe = fopen(strict_dialog, "rb");
    assert(!probe);
    probe = fopen(strict_ls, "rb");
    assert(!probe);
    dcadec_waveout_close(strict);

    /* Second batch: L and R are newly added unrelated planes inserted
     * before Ls/Rs, so the Ls/Rs plane indices change. LFE is appended.
     * Dialogue must still map to C, ambient still to Ls then Rs. */
    int b2_c[]   = { 1010, 1011 };
    int b2_l[]   = { 5000, 5010 };
    int b2_r[]   = { -5000, -5010 };
    int b2_ls[]  = { 230, 240 };
    int b2_rs[]  = { -230, -240 };
    int b2_lfe[] = { 70, 71 };
    int *batch2[] = { b2_c, b2_l, b2_r, b2_ls, b2_rs, b2_lfe };
    int mask2 = BIT(C) | BIT(L) | BIT(R) | BIT(Ls) | BIT(Rs) | BIT(LFE1);
    assert(dcadec_waveout_write(stem, batch2, 2, mask2, 48000, 16) == 0);
    dcadec_waveout_close(stem);

    /* Exactly the two accepted batches were persisted: 3 frames from the
     * first plus 2 from the second. The two rejected requests between them
     * appended nothing, otherwise any track would hold more frames. */

    /* Dialogue stem: mono, target mask C, five C frames in order. */
    wav_read(dialog_path, &w);
    assert(w.format_tag == 0xfffe && w.channels == 1);
    assert(w.sample_rate == 48000 && w.bits == 16 && w.block_align == 2);
    assert(w.channel_mask == BIT(C) && w.frames == frames_after_first + 2);
    int expect_c[] = { 1000, 1001, 1002, 1010, 1011 };
    for (long i = 0; i < 5; i++)
        assert(wav_sample16(dialog_path, w.data_off, i) == expect_c[i]);

    /* Ambient stem: stereo, target mask Ls|Rs, slot 0 = Ls, slot 1 = Rs,
     * including signs, across both batches despite the plane reordering. */
    wav_read(ambient_path, &w);
    assert(w.format_tag == 0xfffe && w.channels == 2);
    assert(w.block_align == 4 && w.channel_mask == (BIT(Ls) | BIT(Rs)));
    assert(w.frames == frames_after_first + 2);
    int expect_ls[] = { 200, 210, 220, 230, 240 };
    int expect_rs[] = { -200, -210, -220, -230, -240 };
    for (long i = 0; i < 5; i++) {
        assert(wav_sample16(ambient_path, w.data_off, i * 2) == expect_ls[i]);
        assert(wav_sample16(ambient_path, w.data_off, i * 2 + 1) == expect_rs[i]);
    }

    /* Ls is reused by a second output; it carries the same five frames. */
    wav_read(lsm_path, &w);
    assert(w.channels == 1 && w.channel_mask == BIT(Ls));
    assert(w.frames == frames_after_first + 2);
    for (long i = 0; i < 5; i++)
        assert(wav_sample16(lsm_path, w.data_off, i) == expect_ls[i]);
    puts("splitting plan: target masks, frame counts, L/R and signs ok; "
         "reorder-safe mapping and source reuse ok");

    /* -------------------------------------------------------------- */
    /* After a rejection, a legal block is still accepted             */
    /* -------------------------------------------------------------- */
    path_join(path, sizeof path, dir, "recover.wav");
    int rec_spk[] = { BIT(C) };
    struct dcadec_waveout_plan rec_plan[] = {
        { path, BIT(C), 1, rec_spk },
    };
    struct dcadec_waveout *rec = dcadec_waveout_open_plan(rec_plan, 1, 0);
    assert(rec);
    int rc1[] = { 1, 2, 3 };
    int *rc1_pcm[] = { rc1 };
    assert(dcadec_waveout_write(rec, rc1_pcm, 3, BIT(C), 48000, 16) == 0);

    int rl[] = { 9 };
    int *rl_pcm[] = { rl };
    assert(dcadec_waveout_write(rec, rl_pcm, 1, BIT(L), 48000, 16)
           == -DCADEC_EINVAL);
    assert(dcadec_waveout_failed_track(rec) == -1);

    int rc2[] = { 4, 5 };
    int *rc2_pcm[] = { rc2 };
    assert(dcadec_waveout_write(rec, rc2_pcm, 2, BIT(C), 48000, 16) == 0);
    dcadec_waveout_close(rec);

    wav_read(path, &w);
    assert(w.frames == 5 && w.channel_mask == BIT(C));
    int expect_rec[] = { 1, 2, 3, 4, 5 };
    for (long i = 0; i < 5; i++)
        assert(wav_sample16(path, w.data_off, i) == expect_rec[i]);
    puts("rejection leaves session usable: legal block accepted afterwards");

    /* -------------------------------------------------------------- */
    /* Disk failure stops the session and names the failed track      */
    /* -------------------------------------------------------------- */
    char good_path[1024], bad_path[1024];
    path_join(good_path, sizeof good_path, dir, "io_good.wav");
    path_join(bad_path, sizeof bad_path, dir, "no_such_dir/io_bad.wav");
    int good_spk[] = { BIT(C) }, bad_spk[] = { BIT(L) };
    struct dcadec_waveout_plan io_plan[] = {
        { good_path, BIT(C), 1, good_spk },
        { bad_path,  BIT(L), 1, bad_spk  },
    };
    struct dcadec_waveout *io = dcadec_waveout_open_plan(io_plan, 2, 0);
    assert(io);
    int io_c[] = { 42 }, io_l[] = { 43 };
    int *io_pcm[] = { io_c, io_l };
    int io_mask = BIT(C) | BIT(L);
    assert(dcadec_waveout_write(io, io_pcm, 1, io_mask, 48000, 16)
           == -DCADEC_EIO);
    assert(dcadec_waveout_failed_track(io) == 1);
    /* The session is stopped: every later write is refused. */
    assert(dcadec_waveout_write(io, io_pcm, 1, io_mask, 48000, 16)
           == -DCADEC_EIO);
    dcadec_waveout_close(io);
    /* Earlier track exists but never received PCM frames. */
    wav_read(good_path, &w);
    assert(w.frames == 0 && w.channel_mask == BIT(C));
    puts("disk failure: session stopped and failed track index reported");

    /* -------------------------------------------------------------- */
    /* Highest speaker bit (0x80000000, negative as int) stays valid   */
    /* -------------------------------------------------------------- */
    path_join(path, sizeof path, dir, "highbit.wav");
    int hb_spk[] = { BIT(RSV4) };
    struct dcadec_waveout_plan hb_plan[] = {
        { path, BIT(RSV4), 1, hb_spk },
    };
    struct dcadec_waveout *hb = dcadec_waveout_open_plan(hb_plan, 1, 0);
    assert(hb);
    int hb_pcm[] = { -1234, 2345 };
    int *hb_planes[] = { hb_pcm };
    assert(dcadec_waveout_write(hb, hb_planes, 2, BIT(RSV4), 48000, 16) == 0);
    dcadec_waveout_close(hb);

    wav_read(path, &w);
    assert(w.channels == 1 && w.channel_mask == (int)0x80000000 && w.frames == 2);
    assert(wav_sample16(path, w.data_off, 0) == -1234);
    assert(wav_sample16(path, w.data_off, 1) == 2345);
    puts("high speaker bit (sign bit of int mask): header and samples ok");

    /* -------------------------------------------------------------- */
    /* Invalid plans are refused at open time                         */
    /* -------------------------------------------------------------- */
    int two_spk[] = { BIT(L), BIT(R) };
    int dup_spk[] = { BIT(L), BIT(L) };
    int multibit_spk[] = { BIT(L) | BIT(R) };
    int l_spk[] = { BIT(L) };
    int r_spk[] = { BIT(R) };
    char a_path[1024];
    path_join(a_path, sizeof a_path, dir, "pa.wav");

    assert(dcadec_waveout_open_plan(NULL, 1, 0) == NULL);
    assert(dcadec_waveout_open_plan(plan, 0, 0) == NULL);

    struct dcadec_waveout_plan bad_mask_count = { a_path, BIT(L), 2, two_spk };
    assert(dcadec_waveout_open_plan(&bad_mask_count, 1, 0) == NULL);

    struct dcadec_waveout_plan bad_dup = { a_path, BIT(L) | BIT(R), 2, dup_spk };
    assert(dcadec_waveout_open_plan(&bad_dup, 1, 0) == NULL);

    struct dcadec_waveout_plan bad_multibit = { a_path, BIT(L), 1, multibit_spk };
    assert(dcadec_waveout_open_plan(&bad_multibit, 1, 0) == NULL);

    struct dcadec_waveout_plan bad_name = { NULL, BIT(L), 1, two_spk };
    assert(dcadec_waveout_open_plan(&bad_name, 1, 0) == NULL);

    struct dcadec_waveout_plan dup_name[] = {
        { a_path, BIT(L), 1, l_spk },
        { a_path, BIT(R), 1, r_spk },
    };
    assert(dcadec_waveout_open_plan(dup_name, 2, 0) == NULL);
    puts("invalid plans refused: mask/slot mismatch, duplicate slots and "
         "names, multi-bit speakers");

    puts("ALL WAVEOUT PLAN TESTS PASSED");
    return 0;
}
