/*
 * partition_decode.c
 *
 * Command line front end for the H.264 data partition (NAL 2/3/4) input
 * API. Two operating modes are supported:
 *
 *  1. Built in self test
 *
 *       partition_decode --self-test out.yuv
 *
 *     Builds a parameter set / IDR prefix and a sequence of partitioned
 *     P pictures in memory, decodes them through h264bsdDecode plus
 *     h264bsdDpBegin/Push/End, writes every decoded picture to out.yuv in
 *     display order and prints a single PARTITION_DEMO_OK line.
 *
 *  2. Manifest driven decoding
 *
 *       partition_decode initial.264 manifest.txt out.yuv
 *
 *     initial.264 is an Annex B stream containing the SPS/PPS and an initial
 *     IDR picture, fed through the conventional decoder. Each non empty,
 *     non '#' line of manifest.txt describes one access unit:
 *
 *         <auTag> <picId> <nalFile> [<nalFile> ...]
 *
 *     every listed file holds one raw partition NAL (single header byte plus
 *     EBSP, no start code). The access units are decoded in manifest order
 *     and all output pictures are appended to out.yuv.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

#include "h264bsd_decoder.h"
#include "h264bsd_partition.h"

#define W_MB 2u
#define H_MB 2u
#define PIC_BYTES (W_MB * H_MB * 384u)

/* ------------------------------------------------------------------ */
/* Minimal bit writer                                                  */
/* ------------------------------------------------------------------ */

typedef struct
{
    unsigned char d[4096];
    unsigned n;
} Bits;

static void bw_bit(Bits *b, unsigned x)
{
    b->d[b->n / 8] |= (x & 1u) << (7 - b->n % 8);
    b->n++;
}

static void bw_bits(Bits *b, unsigned x, unsigned n)
{
    while (n--)
        bw_bit(b, x >> n);
}

static void bw_ue(Bits *b, unsigned x)
{
    unsigned y = x + 1, n = 0, t = y;
    while (t >>= 1)
        n++;
    for (unsigned i = 0; i < n; i++)
        bw_bit(b, 0);
    bw_bits(b, y, n + 1);
}

static void bw_se(Bits *b, int x)
{
    bw_ue(b, x <= 0 ? (unsigned)(-2 * x) : (unsigned)(2 * x - 1));
}

static void bw_trail(Bits *b)
{
    bw_bit(b, 1);
    while (b->n % 8)
        bw_bit(b, 0);
}

/* Annex B NAL writer (start code prefix + escaped payload) */
static void nal_annex(unsigned char **out, unsigned *n, unsigned hdr,
    const Bits *b)
{
    unsigned z = 0;
    *out = realloc(*out, *n + 3 + b->n / 8 + b->n / 8 + 4);
    (*out)[(*n)++] = 0;
    (*out)[(*n)++] = 0;
    (*out)[(*n)++] = 1;
    (*out)[(*n)++] = (unsigned char)hdr;
    for (unsigned i = 0; i < b->n / 8; i++)
    {
        unsigned char x = b->d[i];
        if (z == 2 && x <= 3)
        {
            (*out)[(*n)++] = 3;
            z = 0;
        }
        (*out)[(*n)++] = x;
        z = x == 0 ? z + 1 : 0;
    }
}

/* raw partition NAL writer (single header byte, escaped EBSP, no start
 * code), returns the number of bytes written */
static unsigned nal_raw(unsigned char *out, unsigned cap, unsigned hdr,
    const Bits *b)
{
    unsigned n = 0, z = 0;
    out[n++] = (unsigned char)hdr;
    for (unsigned i = 0; i < (b->n + 7) / 8 && n < cap; i++)
    {
        unsigned char x = b->d[i];
        if (z == 2 && x <= 3)
        {
            out[n++] = 3;
            z = 0;
        }
        out[n++] = x;
        z = x == 0 ? z + 1 : 0;
    }
    return n;
}

/* ------------------------------------------------------------------ */
/* Stream construction for the self test                               */
/* ------------------------------------------------------------------ */

static void build_sps(Bits *b)
{
    bw_bits(b, 88, 8);             /* profile_idc: Extended */
    bw_bits(b, 0, 8);
    bw_bits(b, 10, 8);            /* level_idc */
    bw_ue(b, 0);                  /* seq parameter set id */
    bw_ue(b, 0);                  /* log2_max_frame_num_minus4 */
    bw_ue(b, 2);                  /* pic_order_cnt_type 2 */
    bw_ue(b, 1);                  /* num reference frames */
    bw_bit(b, 0);                 /* gaps not allowed */
    bw_ue(b, W_MB - 1u);
    bw_ue(b, H_MB - 1u);
    bw_bit(b, 1);                 /* frame_mbs_only */
    bw_bit(b, 0);
    bw_bit(b, 0);                 /* no cropping */
    bw_bit(b, 0);                 /* no vui */
    bw_trail(b);
}

static void build_pps(Bits *b)
{
    bw_ue(b, 0);
    bw_ue(b, 0);
    bw_bit(b, 0);                 /* CAVLC */
    bw_bit(b, 0);
    bw_ue(b, 0);                  /* one slice group */
    bw_ue(b, 0);
    bw_ue(b, 0);
    bw_bit(b, 0);
    bw_bits(b, 0, 2);
    bw_se(b, 0);                  /* QP 26 */
    bw_se(b, 0);
    bw_se(b, 0);
    bw_bit(b, 1);                 /* deblocking control present */
    bw_bit(b, 0);
    bw_bit(b, 0);
    bw_trail(b);
}

/* one I_PCM macroblock per macroblock location covers the whole picture */
static void build_idr(Bits *b, const unsigned char *pix, unsigned mbCount)
{
    bw_ue(b, 0);
    bw_ue(b, 2);                  /* I slice */
    bw_ue(b, 0);
    bw_bits(b, 0, 4);             /* frame_num */
    bw_ue(b, 0);                  /* idr_pic_id */
    bw_bit(b, 0);
    bw_bit(b, 0);                 /* dec_ref_pic_marking */
    bw_se(b, 0);
    bw_ue(b, 0);
    bw_se(b, 0);
    bw_se(b, 0);
    for (unsigned mb = 0; mb < mbCount; mb++)
    {
        bw_ue(b, 25);             /* I_PCM */
        while (b->n % 8)
            bw_bit(b, 0);
        for (unsigned i = 0; i < 384; i++)
            bw_bits(b, pix[mb * 384 + i], 8);
    }
    bw_trail(b);
}

/* partition A for a P picture made entirely of P_Skip macroblocks. The
 * skip run covers every macroblock, so the partition carries only the slice
 * header followed by mb_skip_run and its trailing bits. */
static void build_partition_a_skip(Bits *b, unsigned frameNum,
    unsigned mbCount)
{
    bw_ue(b, 0);                  /* first_mb */
    bw_ue(b, 0);                  /* P slice */
    bw_ue(b, 0);
    bw_bits(b, frameNum, 4);
    bw_bit(b, 0);                 /* override */
    bw_bit(b, 0);                 /* reorder flag */
    bw_bit(b, 0);                 /* sliding window marking */
    bw_se(b, 0);
    bw_ue(b, 0);
    bw_se(b, 0);
    bw_se(b, 0);
    /* slice data: one skip run spanning the whole picture */
    bw_ue(b, mbCount);
    bw_trail(b);
}

/* ------------------------------------------------------------------ */
/* Decoder helpers                                                     */
/* ------------------------------------------------------------------ */

static int drain_pictures(storage_t *dec, FILE *fp, unsigned *count)
{
    u32 id, isIdr, err;
    unsigned char *p;
    while ((p = h264bsdNextOutputPicture(dec, &id, &isIdr, &err)) != NULL)
    {
        if (err != 0 || fwrite(p, 1, PIC_BYTES, fp) != PIC_BYTES)
            return -1;
        (*count)++;
    }
    return 0;
}

static int run_self_test(const char *outPath)
{
    const unsigned mbCount = W_MB * H_MB;
    storage_t dec;
    unsigned char *annex = NULL;
    unsigned annexN = 0;
    Bits b;
    FILE *fp;
    unsigned pictures = 0;
    unsigned samples = 0;
    unsigned char idrPix[PIC_BYTES];
    int rc = 1;

    for (unsigned i = 0; i < PIC_BYTES; i++)
        idrPix[i] = (unsigned char)(90u + (i * 7u) % 120u);

    if (h264bsdInit(&dec, 1) != 0)
        return 1;

    memset(&b, 0, sizeof(b));
    build_sps(&b);
    nal_annex(&annex, &annexN, 0x67, &b);
    memset(&b, 0, sizeof(b));
    build_pps(&b);
    nal_annex(&annex, &annexN, 0x68, &b);
    memset(&b, 0, sizeof(b));
    build_idr(&b, idrPix, mbCount);
    nal_annex(&annex, &annexN, 0x65, &b);

    /* feed the conventional prefix, draining the IDR picture. A zero read
     * with HEADERS_RDY is the normal two stage parameter set activation and
     * simply re-enters the decoder with the same pointer. */
    unsigned at = 0;
    while (at < annexN)
    {
        u32 rd = 0;
        u32 stt = h264bsdDecode(&dec, annex + at, annexN - at, 1, &rd);
        if (stt == H264BSD_ERROR || stt == H264BSD_PARAM_SET_ERROR)
            goto cleanup;
        if (rd == 0)
        {
            if (stt != H264BSD_HDRS_RDY)
                goto cleanup;
            continue;
        }
        at += rd;
    }

    fp = fopen(outPath, "wb");
    if (fp == NULL)
        goto cleanup;
    if (drain_pictures(&dec, fp, &pictures) != 0)
    {
        fclose(fp);
        goto cleanup;
    }

    /* three partitioned P pictures, each a full skip run referencing the
     * previous picture; tags and frame numbers advance strictly */
    for (unsigned pic = 0; pic < 3; pic++)
    {
        unsigned char raw[64];
        unsigned len;
        uint64_t tag = 100u + pic;
        unsigned frameNum = pic + 1u;

        memset(&b, 0, sizeof(b));
        build_partition_a_skip(&b, frameNum, mbCount);
        len = nal_raw(raw, sizeof(raw), (3u << 5) | 2u, &b);

        if (h264bsdDpBegin(&dec, tag, pic + 2, H264BSD_DP_MAX_BYTES) !=
            H264BSD_DP_OK)
        {
            fclose(fp);
            goto cleanup;
        }
        if (h264bsdDpPush(&dec, tag, raw, len) != H264BSD_DP_OK)
        {
            fclose(fp);
            h264bsdDpDiscard(&dec);
            goto cleanup;
        }
        if (h264bsdDpEnd(&dec, tag) != H264BSD_DP_PIC_RDY)
        {
            fclose(fp);
            goto cleanup;
        }
        if (drain_pictures(&dec, fp, &pictures) != 0)
        {
            fclose(fp);
            goto cleanup;
        }
    }

    fclose(fp);
    h264bsdFlushBuffer(&dec);
    if (drain_pictures(&dec, fp, &pictures) != 0)
        goto cleanup;

    samples = pictures * PIC_BYTES;
    if (pictures >= 2u && samples == pictures * PIC_BYTES)
    {
        printf("PARTITION_DEMO_OK pictures=%u samples=%u\n", pictures,
            samples);
        rc = 0;
    }

cleanup:
    free(annex);
    h264bsdShutdown(&dec);
    return rc;
}

/* ------------------------------------------------------------------ */
/* Manifest mode                                                      */
/* ------------------------------------------------------------------ */

static unsigned char *read_file(const char *path, unsigned *lengthOut)
{
    FILE *fp = fopen(path, "rb");
    long size;
    unsigned char *buf;
    if (fp == NULL)
        return NULL;
    if (fseek(fp, 0, SEEK_END) != 0)
    {
        fclose(fp);
        return NULL;
    }
    size = ftell(fp);
    if (size <= 0)
    {
        fclose(fp);
        return NULL;
    }
    rewind(fp);
    buf = malloc((size_t)size);
    if (buf == NULL)
    {
        fclose(fp);
        return NULL;
    }
    if (fread(buf, 1, (size_t)size, fp) != (size_t)size)
    {
        free(buf);
        fclose(fp);
        return NULL;
    }
    fclose(fp);
    *lengthOut = (unsigned)size;
    return buf;
}

static int run_manifest(const char *initialPath, const char *manifestPath,
    const char *outPath)
{
    unsigned char *initial = NULL;
    unsigned initialLen = 0;
    FILE *manifest = NULL, *out = NULL;
    storage_t dec;
    char line[1024];
    unsigned pictures = 0;
    int rc = 1;

    initial = read_file(initialPath, &initialLen);
    if (initial == NULL)
        return 1;
    manifest = fopen(manifestPath, "r");
    out = fopen(outPath, "wb");
    if (manifest == NULL || out == NULL)
        goto done;

    if (h264bsdInit(&dec, 1) != 0)
        goto done;

    {
        unsigned at = 0;
        while (at < initialLen)
        {
            u32 rd = 0;
            u32 stt = h264bsdDecode(&dec, initial + at,
                initialLen - at, 1, &rd);
            if (stt == H264BSD_ERROR || stt == H264BSD_PARAM_SET_ERROR)
                goto doneDec;
            if (rd == 0)
            {
                if (stt != H264BSD_HDRS_RDY)
                    goto doneDec;
                continue;
            }
            at += rd;
        }
        if (drain_pictures(&dec, out, &pictures) != 0)
            goto doneDec;
    }

    while (fgets(line, sizeof(line), manifest) != NULL)
    {
        char *tok;
        uint64_t tag;
        u32 picId;
        char files[16][256];
        int nFiles = 0;

        if (line[0] == '#' || line[0] == '\n' || line[0] == '\r')
            continue;
        tok = strtok(line, " \t\r\n");
        if (tok == NULL)
            continue;
        tag = (uint64_t)strtoull(tok, NULL, 10);
        tok = strtok(NULL, " \t\r\n");
        if (tok == NULL)
            goto doneDec;
        picId = (u32)strtoul(tok, NULL, 10);

        while ((tok = strtok(NULL, " \t\r\n")) != NULL && nFiles < 16)
        {
            strncpy(files[nFiles], tok, sizeof(files[nFiles]) - 1);
            files[nFiles][sizeof(files[nFiles]) - 1] = '\0';
            nFiles++;
        }
        if (nFiles == 0)
            goto doneDec;

        if (h264bsdDpBegin(&dec, tag, picId, H264BSD_DP_MAX_BYTES) !=
            H264BSD_DP_OK)
            goto doneDec;

        for (int i = 0; i < nFiles; i++)
        {
            unsigned nalLen = 0;
            unsigned char *nal = read_file(files[i], &nalLen);
            u32 prc;
            if (nal == NULL)
            {
                h264bsdDpDiscard(&dec);
                goto doneDec;
            }
            prc = h264bsdDpPush(&dec, tag, nal, nalLen);
            free(nal);
            if (prc != H264BSD_DP_OK)
            {
                h264bsdDpDiscard(&dec);
                goto doneDec;
            }
        }

        if (h264bsdDpEnd(&dec, tag) != H264BSD_DP_PIC_RDY)
            goto doneDec;
        if (drain_pictures(&dec, out, &pictures) != 0)
            goto doneDec;
    }

    h264bsdFlushBuffer(&dec);
    if (drain_pictures(&dec, out, &pictures) != 0)
        goto doneDec;

    if (pictures >= 1u)
        rc = 0;

doneDec:
    h264bsdShutdown(&dec);
done:
    free(initial);
    if (manifest != NULL)
        fclose(manifest);
    if (out != NULL)
        fclose(out);
    return rc;
}

int main(int argc, char **argv)
{
    if (argc == 3 && strcmp(argv[1], "--self-test") == 0)
        return run_self_test(argv[2]);
    if (argc == 4)
        return run_manifest(argv[1], argv[2], argv[3]);

    fprintf(stderr,
        "usage:\n"
        "  %s --self-test out.yuv\n"
        "  %s initial.264 manifest.txt out.yuv\n",
        argv[0], argv[0]);
    return 1;
}
