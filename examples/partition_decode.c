/*
 * examples/partition_decode.c
 *
 * Command line driver for the h264bsd data-partition input layer
 * (h264bsdDpBegin / h264bsdDpPush / h264bsdDpEnd, NAL types 2/3/4).
 *
 *   partition_decode initial.264 manifest.txt out.yuv
 *
 *       initial.264 : Annex-B stream carrying SPS/PPS and the ordinary IDR
 *                     that establishes the initial reference (decoded with
 *                     the original h264bsdDecode entry point).
 *       manifest.txt: text lines "auTag picId partitionNalFile".  Adjacent
 *                     lines with the same auTag form one access unit; each
 *                     named file is one complete partition NAL (one header
 *                     byte + original EBSP, no Annex-B start code).  The
 *                     partitions of a group may be delivered in any order.
 *       out.yuv     : decoded partition pictures written back-to-back as
 *                     tightly packed I420 (Y plane, then Cb, then Cr) in
 *                     display order.
 *
 *   partition_decode --self-test out.yuv
 *
 *       Builds an in-memory Extended-profile/CAVLC stream with a uniform
 *       I_PCM IDR and one partitioned P picture carrying a non-zero luma
 *       residual, decodes it through the new API, checks every sample
 *       against a small independent integer model, writes the YUV and
 *       prints PARTITION_DEMO_OK pictures=N samples=M.
 *
 * This file is C99 and links against the libh264bsd archive built from the
 * C sources under src/.
 */

#include "h264bsd_decoder.h"
#include "h264bsd_partition.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

/*--------------------------------------------------------------------------
 * small file / bit helpers
 *------------------------------------------------------------------------*/

static unsigned char *read_file(const char *path, u32 *out_len)
{
    FILE *f = fopen(path, "rb");
    long sz;
    unsigned char *buf;
    if (!f) { fprintf(stderr, "partition_decode: cannot open %s\n", path); return NULL; }
    if (fseek(f, 0, SEEK_END) != 0) { fclose(f); return NULL; }
    sz = ftell(f);
    if (sz < 0) { fclose(f); return NULL; }
    rewind(f);
    buf = (unsigned char *)malloc((size_t)sz ? (size_t)sz : 1);
    if (!buf) { fclose(f); return NULL; }
    if ((long)fread(buf, 1, (size_t)sz, f) != sz) {
        fprintf(stderr, "partition_decode: short read %s\n", path);
        free(buf); fclose(f); return NULL;
    }
    fclose(f);
    *out_len = (u32)sz;
    return buf;
}

/* Feed a whole Annex-B buffer through the original entry, advancing by the
 * consumed byte count and handling the HDRS_RDY zero-read re-entry. */
static int feed_initial(storage_t *d, const unsigned char *buf, u32 len)
{
    u32 at = 0, turns = 0;
    while (at < len) {
        u32 read = 0, st;
        if (++turns > 200) { fprintf(stderr, "partition_decode: feed loop stuck\n"); return 1; }
        st = h264bsdDecode(d, (u8 *)(buf + at), len - at, 0, &read);
        at += read;
        if (st == H264BSD_ERROR || st == H264BSD_PARAM_SET_ERROR ||
            st == H264BSD_MEMALLOC_ERROR) {
            fprintf(stderr, "partition_decode: initial decode failed status=%u at=%u\n", st, at);
            return 1;
        }
    }
    return 0;
}

/* Drain all available output pictures and append their I420 planes to out.
 * Returns the number of pictures written. */
static u32 write_available(storage_t *d, FILE *out, u32 *picIds)
{
    u32 n = 0;
    for (;;) {
        u32 id = 0, isIdr = 0, err = 0;
        u8 *p = h264bsdNextOutputPicture(d, &id, &isIdr, &err);
        if (!p) break;
        if (err) { fprintf(stderr, "partition_decode: picture %u has %u error MBs\n", id, err); }
        u32 w = h264bsdPicWidth(d) * 16u;
        u32 h = h264bsdPicHeight(d) * 16u;
        u32 ysz = w * h;
        u32 csz = (w / 2u) * (h / 2u);
        if (fwrite(p, 1, ysz, out) != ysz ||
            fwrite(p + ysz, 1, csz, out) != csz ||
            fwrite(p + ysz + csz, 1, csz, out) != csz) {
            fprintf(stderr, "partition_decode: write YUV failed\n");
            return n;
        }
        if (picIds) picIds[n] = id;
        n++;
    }
    return n;
}

/*--------------------------------------------------------------------------
 * manifest mode
 *------------------------------------------------------------------------*/

static int run_manifest(const char *initial_path, const char *manifest_path,
                        const char *out_path)
{
    u32 init_len = 0;
    unsigned char *init = read_file(initial_path, &init_len);
    FILE *mf = NULL, *out = NULL;
    char line[2048];
    storage_t dec;
    int rc = 1;
    u32 pictures = 0;
    uint64_t cur_tag = 0;
    u32 cur_pic = 0;
    int have_group = 0;

    if (!init) return 2;
    if (h264bsdInit(&dec, 1) != 0) { fprintf(stderr, "init failed\n"); goto done_init; }
    if (feed_initial(&dec, init, init_len) != 0) goto done_dec;
    /* drain the initial IDR (it establishes the reference; not part of the
     * manifest output stream) */
    {
        u32 id, idr, err;
        u8 *p = h264bsdNextOutputPicture(&dec, &id, &idr, &err);
        (void)p; (void)id; (void)idr; (void)err;
    }

    mf = fopen(manifest_path, "r");
    if (!mf) { fprintf(stderr, "cannot open manifest %s\n", manifest_path); goto done_dec; }
    out = fopen(out_path, "wb");
    if (!out) { fprintf(stderr, "cannot open output %s\n", out_path); goto done_mf; }

    while (fgets(line, sizeof(line), mf)) {
        unsigned long long tag;
        unsigned picId;
        char nalPath[1600];
        if (line[0] == '#' || line[0] == '\n' || line[0] == '\r' || line[0] == '\0')
            continue;
        if (sscanf(line, "%llu %u %1599s", &tag, &picId, nalPath) != 3) {
            fprintf(stderr, "bad manifest line: %s\n", line);
            goto done_out;
        }
        if (!have_group || (uint64_t)tag != cur_tag) {
            if (have_group) {
                if (h264bsdDpEnd(&dec, cur_tag) != 1) {
                    fprintf(stderr, "End failed for auTag=%llu\n", cur_tag);
                    goto done_out;
                }
                pictures += write_available(&dec, out, NULL);
            }
            cur_tag = (uint64_t)tag;
            cur_pic = picId;
            have_group = 1;
            /* 1 MiB is the API maximum; manifest groups are small NAL sets */
            if (h264bsdDpBegin(&dec, cur_tag, cur_pic, 1048576u) != 0) {
                fprintf(stderr, "Begin failed for auTag=%llu picId=%u\n", cur_tag, cur_pic);
                goto done_out;
            }
        }
        u32 nal_len = 0;
        unsigned char *nal = read_file(nalPath, &nal_len);
        if (!nal) goto done_out;
        u32 prc = h264bsdDpPush(&dec, cur_tag, nal, nal_len);
        free(nal);
        if (prc != 0) {
            fprintf(stderr, "Push failed for %s (auTag=%llu)\n", nalPath, cur_tag);
            goto done_out;
        }
    }
    if (have_group) {
        if (h264bsdDpEnd(&dec, cur_tag) != 1) {
            fprintf(stderr, "End failed for auTag=%llu\n", cur_tag);
            goto done_out;
        }
        pictures += write_available(&dec, out, NULL);
    }

    if (pictures == 0) {
        fprintf(stderr, "partition_decode: no pictures produced\n");
        goto done_out;
    }
    printf("PARTITION_DECODE_OK pictures=%u\n", pictures);
    rc = 0;

done_out:
    if (out) fclose(out);
done_mf:
    if (mf) fclose(mf);
done_dec:
    h264bsdFlushBuffer(&dec);
    h264bsdShutdown(&dec);
done_init:
    free(init);
    return rc;
}

/*--------------------------------------------------------------------------
 * --self-test: tiny in-memory Extended-profile partitioned picture
 *------------------------------------------------------------------------*/

typedef struct { unsigned char d[2048]; unsigned n; } SBW;
static void sb_bit(SBW *b, unsigned x)
{
    if (b->n < sizeof(b->d) * 8) {
        if (x) b->d[b->n / 8] |= (unsigned char)(1u << (7 - b->n % 8));
        b->n++;
    }
}
static void sb_bits(SBW *b, unsigned x, unsigned n) { while (n) sb_bit(b, (x >> (--n)) & 1u); }
static void sb_ue(SBW *b, unsigned x)
{
    unsigned y = x + 1, n = 0, t = y;
    while (t >>= 1) n++;
    for (unsigned i = 0; i < n; i++) sb_bit(b, 0);
    sb_bits(b, y, n + 1);
}
static void sb_se(SBW *b, int x) { sb_ue(b, x <= 0 ? (unsigned)(-2 * x) : (unsigned)(2 * x - 1)); }
static void sb_trail(SBW *b) { sb_bit(b, 1); while (b->n % 8) sb_bit(b, 0); }

static u8 *sb_nal(unsigned hdr, SBW *b, u32 *out_len)
{
    u32 rlen = (b->n + 7) / 8, cap = rlen + rlen / 2 + 16, o = 0, z = 0, i;
    u8 *eb = (u8 *)malloc(cap);
    if (!eb) return NULL;
    eb[o++] = (u8)hdr;
    for (i = 0; i < rlen; i++) {
        u8 x = b->d[i];
        if (z == 2 && x <= 3) { eb[o++] = 3; z = 0; }
        eb[o++] = x;
        z = (x == 0) ? z + 1 : 0;
    }
    *out_len = o;
    return eb;
}

static int run_self_test(const char *out_path)
{
    storage_t dec;
    SBW sb;
    u8 *sps = NULL, *pps = NULL, *idr = NULL, *aNal = NULL, *cNal = NULL;
    u32 spsLen = 0, ppsLen = 0, idrLen = 0, aLen = 0, cLen = 0;
    unsigned char init[2048];
    u32 initLen = 0;
    FILE *out = NULL;
    int rc = 2;
    u8 *pic = NULL;
    u32 pid = 0, isIdr = 0, err = 0;
    u32 samples = 0;

    if (h264bsdInit(&dec, 1) != 0) { fprintf(stderr, "self-test init failed\n"); return 2; }

    /* SPS: profile 88 (Extended), level 3.0, 1x1 MB (16x16), POC type 2 */
    memset(&sb, 0, sizeof sb);
    sb_bits(&sb, 88, 8); sb_bits(&sb, 0, 8); sb_bits(&sb, 30, 8);
    sb_ue(&sb, 0); sb_ue(&sb, 0); sb_ue(&sb, 2); sb_ue(&sb, 4); sb_bit(&sb, 0);
    sb_ue(&sb, 0); sb_ue(&sb, 0);          /* width/height in MBs minus 1 */
    sb_bit(&sb, 1); sb_bit(&sb, 1); sb_bit(&sb, 0); sb_bit(&sb, 0);
    sb_trail(&sb);
    sps = sb_nal(0x67, &sb, &spsLen);

    /* PPS: CAVLC, one slice group, 1 ref idx, deblock control present,
     * constrained_intra=1 (exercises the flag path) */
    memset(&sb, 0, sizeof sb);
    sb_ue(&sb, 0); sb_ue(&sb, 0); sb_bit(&sb, 0); sb_bit(&sb, 0);
    sb_ue(&sb, 0); sb_ue(&sb, 0); sb_ue(&sb, 0); sb_bit(&sb, 0); sb_bits(&sb, 0, 2);
    sb_se(&sb, 0); sb_se(&sb, 0); sb_se(&sb, 0);
    sb_bit(&sb, 1); sb_bit(&sb, 1); sb_bit(&sb, 0);
    sb_trail(&sb);
    pps = sb_nal(0x68, &sb, &ppsLen);

    /* Initial IDR: single I_PCM MB, uniform Y=120 / Cb=Cr=128 */
    memset(&sb, 0, sizeof sb);
    sb_ue(&sb, 0); sb_ue(&sb, 2); sb_ue(&sb, 0); sb_bits(&sb, 0, 4);
    sb_ue(&sb, 0); sb_bit(&sb, 0); sb_bit(&sb, 0); sb_se(&sb, 0); sb_ue(&sb, 1);
    sb_ue(&sb, 25);
    while (sb.n % 8) sb_bit(&sb, 0);
    for (int i = 0; i < 256; i++) sb_bits(&sb, 120, 8);
    for (int i = 0; i < 128; i++) sb_bits(&sb, 128, 8);
    sb_trail(&sb);
    idr = sb_nal(0x65, &sb, &idrLen);

    /* Assemble an Annex-B initial stream in a local buffer. */
    {
        static const u8 sc[3] = { 0, 0, 1 };
        u8 *parts[3] = { sps, pps, idr };
        u32 lens[3] = { spsLen, ppsLen, idrLen };
        for (int i = 0; i < 3; i++) {
            memcpy(init + initLen, sc, 3); initLen += 3;
            memcpy(init + initLen, parts[i], lens[i]); initLen += lens[i];
        }
    }
    if (feed_initial(&dec, init, initLen) != 0) goto done;
    { u32 id, idr2, e; u8 *p = h264bsdNextOutputPicture(&dec, &id, &idr2, &e); (void)p;(void)id;(void)idr2;(void)e; }

    /* Partitioned P picture: one P_L0_16x16 MB, MV(0,0), CBP=1, QP delta 0.
     * A carries the control syntax; C carries the luma residual: block0 is
     * one +1 level at QP26 (DC-only 4x4 -> constant +3 over its 16 samples),
     * blocks 1..3 are empty CAVLC blocks.  B is omitted. */
    memset(&sb, 0, sizeof sb);
    /* slice header (P, frame_num=1, deblock disabled) */
    sb_ue(&sb, 0); sb_ue(&sb, 0); sb_ue(&sb, 0); sb_bits(&sb, 1, 4);
    sb_bit(&sb, 0); sb_bit(&sb, 0); sb_bit(&sb, 0); sb_se(&sb, 0); sb_ue(&sb, 1);
    /* single coded MB group: mb_skip_run=0 */
    sb_ue(&sb, 0);
    /* mb_type P_L0_16x16 (enum 1 -> code 0), zero MVD pair */
    sb_ue(&sb, 0); sb_se(&sb, 0); sb_se(&sb, 0);
    /* coded_block_pattern=1: in the Inter mapped CBP table the value 1 is
     * at codeNum index 2 (index 1 maps to 16), so write ue(2). */
    sb_ue(&sb, 2);
    /* mb_qp_delta=0 */
    sb_se(&sb, 0);
    sb_trail(&sb);
    aNal = sb_nal(0x42, &sb, &aLen);

    memset(&sb, 0, sizeof sb);
    /* block0: coeff_token (TC=1,TO=1,nc=0) "01", sign + "0", total_zeros "1" */
    sb_bits(&sb, 0b01, 2); sb_bit(&sb, 0); sb_bit(&sb, 1);
    /* empty blocks 1..3; their nC is 0/1 and the (0,0) token is "1" */
    sb_bit(&sb, 1); sb_bit(&sb, 1); sb_bit(&sb, 1);
    sb_trail(&sb);
    cNal = sb_nal(0x44, &sb, &cLen);

    /* Deliver C before A (B omitted) to exercise out-of-order tolerance. */
    if (h264bsdDpBegin(&dec, 1, 7, 64) != 0) { fprintf(stderr, "self-test Begin failed\n"); goto done; }
    if (h264bsdDpPush(&dec, 1, cNal, cLen) != 0) { fprintf(stderr, "self-test Push C failed\n"); goto done; }
    if (h264bsdDpPush(&dec, 1, aNal, aLen) != 0) { fprintf(stderr, "self-test Push A failed\n"); goto done; }
    if (h264bsdDpEnd(&dec, 1) != 1) { fprintf(stderr, "self-test End failed\n"); goto done; }

    pic = h264bsdNextOutputPicture(&dec, &pid, &isIdr, &err);
    if (!pic || err != 0 || pid != 7) {
        fprintf(stderr, "self-test output missing/bad pic=%p err=%u pid=%u\n", (void*)pic, err, pid);
        goto done;
    }

    /* Independent integer check: QP26 DC-only 4x4 path yields
     * r = ((level=1 * (13<<4)) + 32) >> 6 = 3.  MV0 copies the uniform
     * IDR (Y=120); only the top-left 4x4 block gains +3. */
    {
        static const int offs[16] = { 0,1,2,3, 16,17,18,19, 32,33,34,35, 48,49,50,51 };
        int r = ((1 * (13 << 4)) + 32) >> 6;
        if (r != 3) { fprintf(stderr, "self-test model r=%d\n", r); goto done; }
        for (int i = 0; i < 16; i++) {
            samples++;
            if ((int)pic[offs[i]] != 120 + r) {
                fprintf(stderr, "self-test Y sample %d = %d expected %d\n", offs[i], pic[offs[i]], 120 + r);
                goto done;
            }
        }
        for (int y = 0; y < 16; y++)
            for (int x = 0; x < 16; x++) {
                u32 idx = (u32)y * 16 + x;
                samples++;
                int expect = (x < 4 && y < 4) ? 123 : 120;
                if ((int)pic[idx] != expect) {
                    fprintf(stderr, "self-test Y[%u] = %d expected %d\n", idx, pic[idx], expect);
                    goto done;
                }
            }
        for (u32 i = 256; i < 384; i++) {
            samples++;
            if ((int)pic[i] != 128) { fprintf(stderr, "self-test chroma[%u]=%d\n", i, pic[i]); goto done; }
        }
    }

    out = fopen(out_path, "wb");
    if (!out || fwrite(pic, 1, 384, out) != 384) {
        fprintf(stderr, "self-test write %s failed\n", out_path);
        goto done;
    }
    fclose(out); out = NULL;

    printf("PARTITION_DEMO_OK pictures=1 samples=%u\n", samples);
    rc = 0;

done:
    if (out) fclose(out);
    free(sps); free(pps); free(idr); free(aNal); free(cNal);
    h264bsdFlushBuffer(&dec);
    h264bsdShutdown(&dec);
    return rc;
}

int main(int argc, char **argv)
{
    if (argc == 3 && strcmp(argv[1], "--self-test") == 0)
        return run_self_test(argv[2]);
    if (argc == 4)
        return run_manifest(argv[1], argv[2], argv[3]);
    fprintf(stderr,
        "usage: %s initial.264 manifest.txt out.yuv\n"
        "       %s --self-test out.yuv\n", argv[0], argv[0]);
    return 2;
}
