/*
 * oapv_app_crop: crop and retile an APV primary-frame PBU with the
 * oapv_crop_frame() coefficient-preserving entry point.
 *
 * usage:
 *   oapv_app_crop input.pbu output.pbu x y w h tile_w tile_h \
 *                 qp_y qp_cb qp_cr
 *
 * The input and output are raw primary-frame PBUs starting at the PBU
 * header (no 4-byte pbu_size prefix, no 'aPv1' AU signature). The output
 * is written through a temporary file and renamed into place only after the
 * API succeeds, so a failed run never leaves a half-written output file.
 */

#include "oapv.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned char *load_file(const char *path, int *size_out)
{
    FILE *f = fopen(path, "rb");
    long n;
    unsigned char *buf;
    if(f == NULL) {
        fprintf(stderr, "oapv_app_crop: cannot open input '%s'\n", path);
        return NULL;
    }
    if(fseek(f, 0, SEEK_END) != 0) {
        fprintf(stderr, "oapv_app_crop: cannot seek '%s'\n", path);
        fclose(f);
        return NULL;
    }
    n = ftell(f);
    if(n <= 0 || n > 0x7fffffffL) {
        fprintf(stderr, "oapv_app_crop: bad input size %ld for '%s'\n", n, path);
        fclose(f);
        return NULL;
    }
    if(fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        return NULL;
    }
    buf = (unsigned char *)malloc((size_t)n);
    if(buf == NULL) {
        fclose(f);
        return NULL;
    }
    if(fread(buf, 1, (size_t)n, f) != (size_t)n) {
        fprintf(stderr, "oapv_app_crop: short read on '%s'\n", path);
        free(buf);
        fclose(f);
        return NULL;
    }
    fclose(f);
    *size_out = (int)n;
    return buf;
}

static int write_file_atomic(const char *path, const unsigned char *data, int size)
{
    char tmp[4096];
    FILE *f;
    int n;
    if(snprintf(tmp, sizeof(tmp), "%s.tmp", path) >= (int)sizeof(tmp)) {
        fprintf(stderr, "oapv_app_crop: output path too long\n");
        return -1;
    }
    f = fopen(tmp, "wb");
    if(f == NULL) {
        fprintf(stderr, "oapv_app_crop: cannot create temporary '%s'\n", tmp);
        return -1;
    }
    n = (int)fwrite(data, 1, (size_t)size, f);
    if(n != size || fclose(f) != 0) {
        fprintf(stderr, "oapv_app_crop: failed writing '%s'\n", tmp);
        remove(tmp);
        return -1;
    }
    if(rename(tmp, path) != 0) {
        fprintf(stderr, "oapv_app_crop: cannot rename '%s' to '%s'\n", tmp, path);
        remove(tmp);
        return -1;
    }
    return 0;
}

static int parse_int(const char *s, int *out)
{
    char *end = NULL;
    long v = strtol(s, &end, 10);
    if(end == s || *end != '\0' || v < -2147483647L || v > 2147483647L) {
        return -1;
    }
    *out = (int)v;
    return 0;
}

int main(int argc, char **argv)
{
    oapv_crop_cfg_t cfg;
    unsigned char *src = NULL;
    unsigned char *dst = NULL;
    int src_size = 0, written = 0, ret;
    int cap;
    int rc = 1;

    if(argc != 12) {
        fprintf(stderr,
                "usage: %s input.pbu output.pbu x y w h tile_w tile_h "
                "qp_y qp_cb qp_cr\n", argv[0]);
        return 2;
    }

    memset(&cfg, 0, sizeof(cfg));
    if(parse_int(argv[3], &cfg.x) || parse_int(argv[4], &cfg.y) ||
       parse_int(argv[5], &cfg.w) || parse_int(argv[6], &cfg.h) ||
       parse_int(argv[7], &cfg.tile_w) || parse_int(argv[8], &cfg.tile_h) ||
       parse_int(argv[9], &cfg.qp[0]) || parse_int(argv[10], &cfg.qp[1]) ||
       parse_int(argv[11], &cfg.qp[2])) {
        fprintf(stderr, "oapv_app_crop: all geometry and QP arguments must be integers\n");
        return 2;
    }

    src = load_file(argv[1], &src_size);
    if(src == NULL) {
        return 1;
    }

    /* The cropped/retitled PBU is normally not larger than the source; start
       there and grow on OAPV_ERR_OUT_OF_BS_BUF. The API builds its result in
       internal storage and only touches dst on success, so a retry with a
       bigger buffer is safe. */
    cap = src_size + 65536;
    for(;;) {
        free(dst);
        dst = (unsigned char *)malloc((size_t)cap);
        if(dst == NULL) {
            fprintf(stderr, "oapv_app_crop: out of memory (%d bytes)\n", cap);
            goto done;
        }
        written = -1;
        ret = oapv_crop_frame(src, src_size, &cfg, dst, cap, &written);
        if(ret == OAPV_OK) {
            break;
        }
        if(ret != OAPV_ERR_OUT_OF_BS_BUF || cap >= (1 << 28)) {
            fprintf(stderr, "oapv_app_crop: oapv_crop_frame failed: %d\n", ret);
            goto done;
        }
        cap *= 2;
    }

    if(written <= 0 || written > cap) {
        fprintf(stderr, "oapv_app_crop: invalid written size %d\n", written);
        goto done;
    }

    if(write_file_atomic(argv[2], dst, written) != 0) {
        goto done;
    }

    printf("OAPV_CROP_OK %s -> %s input=%d output=%d crop=%dx%d@(%d,%d) "
           "tile=%dx%d qp=%d,%d,%d\n",
           argv[1], argv[2], src_size, written,
           cfg.w, cfg.h, cfg.x, cfg.y, cfg.tile_w, cfg.tile_h,
           cfg.qp[0], cfg.qp[1], cfg.qp[2]);
    rc = 0;

done:
    free(dst);
    free(src);
    return rc;
}
