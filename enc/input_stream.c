/*
 * Streaming input for Thorenc -- chunked Y4M/raw parsing and a bounded
 * display-order lookahead window.  See input_stream.h for the contract.
 *
 * The reader is deliberately conservative: every byte of a frame payload is
 * read through the same chunk buffer, so data arriving in arbitrarily small
 * pieces (pipes, FIFOs) is handled and a raw probe never consumes the first
 * pixel of a non-Y4M stream.
 */

#define _POSIX_C_SOURCE 200809L

#include "input_stream.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>

#include "types.h"
#include "common_frame.h"

struct stream_input
{
    int fd;
    int owns_fd;
    int is_y4m;
    stream_geo_t geo;

    /* Two 4096-byte parse buffers: chunk read data and line accumulation. */
    unsigned char rbuf[STREAM_READ_BUF];
    size_t rpos;
    size_t rlen;                 /* valid bytes are rbuf[rpos .. rlen) */
    char lbuf[STREAM_LINE_MAX];

    char err[256];
};

struct stream_window
{
    stream_input_t *in;
    yuv_frame_t *slot;           /* cap complete input frames */
    int cap;                     /* num_reorder_pics + 2 */
    int next_rel;                /* next segment display frame to load */
    int eof;
    char err[256];
};

static void stream_set_err(stream_input_t *s, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(s->err, sizeof(s->err), fmt, ap);
    va_end(ap);
}

const char *stream_input_error(const stream_input_t *s)
{
    return s ? s->err : "";
}

/* Refill the chunk buffer.  Returns STREAM_OK, STREAM_EOF or STREAM_ERROR. */
static int sb_refill(stream_input_t *s)
{
    if (s->rpos > 0)
    {
        size_t left = s->rlen - s->rpos;
        if (left != 0)
            memmove(s->rbuf, s->rbuf + s->rpos, left);
        s->rlen = left;
        s->rpos = 0;
    }
    if (s->rlen >= sizeof(s->rbuf))
        return STREAM_OK;

    ssize_t n = read(s->fd, s->rbuf + s->rlen, sizeof(s->rbuf) - s->rlen);
    if (n < 0)
    {
        stream_set_err(s, "input read failed: %s", strerror(errno));
        return STREAM_ERROR;
    }
    if (n == 0)
        return STREAM_EOF;
    s->rlen += (size_t)n;
    return STREAM_OK;
}

/* Peek n bytes without consuming them (n <= sizeof rbuf). */
static int sb_peek(stream_input_t *s, unsigned char *dst, size_t n)
{
    while (s->rlen - s->rpos < n)
    {
        int r = sb_refill(s);
        if (r != STREAM_OK)
            return r;
    }
    memcpy(dst, s->rbuf + s->rpos, n);
    return STREAM_OK;
}

/* Read exactly n bytes.  STREAM_EOF is returned only when no byte was read at
 * all (clean boundary); a partial read at EOF is STREAM_ERROR. */
static int sb_read_exact(stream_input_t *s, void *dst, size_t n)
{
    unsigned char *p = (unsigned char *)dst;
    size_t got = 0;

    while (got < n)
    {
        if (s->rpos < s->rlen)
        {
            size_t avail = s->rlen - s->rpos;
            size_t take = avail < n - got ? avail : n - got;
            memcpy(p + got, s->rbuf + s->rpos, take);
            s->rpos += take;
            got += take;
        }
        else
        {
            int r = sb_refill(s);
            if (r == STREAM_ERROR)
                return STREAM_ERROR;
            if (r == STREAM_EOF)
            {
                if (got == 0)
                    return STREAM_EOF;
                stream_set_err(s, "truncated input: short read (%zu of %zu bytes)", got, n);
                return STREAM_ERROR;
            }
        }
    }
    return STREAM_OK;
}

/* Read the remainder of a newline terminated line into s->lbuf starting at
 * offset start (the prefix is already seeded).  '\r' is tolerated.  A line
 * longer than STREAM_LINE_MAX content bytes is an error. */
static int read_line_rest(stream_input_t *s, size_t start)
{
    size_t n = start;

    for (;;)
    {
        unsigned char b;
        int r = sb_read_exact(s, &b, 1);
        if (r == STREAM_EOF)
        {
            if (n == start)
                return STREAM_EOF;
            stream_set_err(s, "unterminated line (missing newline)");
            return STREAM_ERROR;
        }
        if (r != STREAM_OK)
            return STREAM_ERROR;

        if (b == '\n')
            break;
        if (b == '\r')
            continue;
        if (n >= STREAM_LINE_MAX)
        {
            stream_set_err(s, "line exceeds %d bytes", STREAM_LINE_MAX);
            return STREAM_ERROR;
        }
        s->lbuf[n++] = (char)b;
    }
    s->lbuf[n] = '\0';
    return STREAM_OK;
}

static int parse_y4m_header(stream_input_t *s, stream_geo_t *g)
{
    char *p = s->lbuf + 9;          /* skip "YUV4MPEG2" */
    char *end = s->lbuf + strlen(s->lbuf);
    int have_c = 0;

    if (g->width <= 0 || g->height <= 0)
    {
        stream_set_err(s, "YUV4MPEG2 header missing W/H");
        return STREAM_ERROR;
    }

    while (p < end)
    {
        char tag;
        char *val;

        while (p < end && *p == ' ')
            p++;
        if (p >= end)
            break;

        tag = *p++;
        val = p;
        while (p < end && *p != ' ')
            p++;
        if (p < end)
        {
            *p = '\0';              /* NUL terminate the token */
            p++;                    /* move past the separator */
        }

        switch (tag)
        {
        case 'W':
            g->width = atoi(val);
            if (g->width <= 0)
            {
                stream_set_err(s, "invalid Y4M width '%s'", val);
                return STREAM_ERROR;
            }
            break;
        case 'H':
            g->height = atoi(val);
            if (g->height <= 0)
            {
                stream_set_err(s, "invalid Y4M height '%s'", val);
                return STREAM_ERROR;
            }
            break;
        case 'F':
        {
            int num = atoi(val);
            char *colon = strchr(val, ':');
            int den = colon ? atoi(colon + 1) : 0;
            if (num <= 0 || den <= 0)
            {
                stream_set_err(s, "invalid Y4M frame rate '%s'", val);
                return STREAM_ERROR;
            }
            g->fps_num = num;
            g->fps_den = den;
            g->frame_rate = (float)num / (float)den;
            break;
        }
        case 'I':
            if (val[0] != 'p')
            {
                stream_set_err(s, "interlaced Y4M input is not supported (only progressive Ip)");
                return STREAM_ERROR;
            }
            break;
        case 'C':
            have_c = 1;
            if (strcmp(val, "420jpeg") == 0 || strcmp(val, "420") == 0)
            {
                g->subsample = 420;
                g->input_bitdepth = 8;
            }
            else if (strcmp(val, "420p10") == 0)
            {
                /* Y4M p10 samples are little endian in this reader. */
                g->subsample = 420;
                g->input_bitdepth = 10;
            }
            else
            {
                stream_set_err(s,
                               "unsupported Y4M pixel format C%s "
                               "(supported: C420jpeg, C420, C420p10)", val);
                return STREAM_ERROR;
            }
            break;
        case 'A':
        {
            int num = atoi(val);
            char *colon = strchr(val, ':');
            int den = colon ? atoi(colon + 1) : 0;
            if (num > 0 && den > 0)
            {
                g->aspectnum = num;
                g->aspectden = den;
            }
            break;
        }
        case 'X':
            /* X extension tags are allowed and ignored. */
            break;
        default:
            /* Unknown header tags are ignored as well. */
            break;
        }
    }

    if (!have_c || g->subsample != 420)
    {
        stream_set_err(s, "Y4M header does not declare a supported 4:2:0 colorspace");
        return STREAM_ERROR;
    }
    return STREAM_OK;
}

int stream_input_open(stream_input_t **out, const char *path,
                      stream_geo_t *geo, char *err, size_t errsz)
{
    stream_input_t *s;
    unsigned char magic[9];
    int pr;

    if (out == NULL || geo == NULL)
    {
        if (err && errsz)
            snprintf(err, errsz, "stream_input_open: bad arguments");
        return STREAM_ERROR;
    }
    if (err && errsz)
        err[0] = '\0';

    s = (stream_input_t *)calloc(1, sizeof(*s));
    if (s == NULL)
    {
        if (err && errsz)
            snprintf(err, errsz, "out of memory for stream input");
        return STREAM_ERROR;
    }

    if (path == NULL || strcmp(path, "-") == 0)
    {
        s->fd = STDIN_FILENO;
        s->owns_fd = 0;
    }
    else
    {
        s->fd = open(path, O_RDONLY);
        if (s->fd < 0)
        {
            snprintf(err, errsz, "cannot open input '%s': %s", path, strerror(errno));
            free(s);
            return STREAM_ERROR;
        }
        s->owns_fd = 1;
    }

    /* Start from the command line geometry; a Y4M header overrides it. */
    s->geo = *geo;
    s->geo.is_y4m = 0;

    /* Probe the magic through the buffer without consuming bytes: for a raw
     * stream the first pixels stay in rbuf and are read as frame payload. */
    pr = sb_peek(s, magic, sizeof(magic));
    if (pr == STREAM_OK && memcmp(magic, "YUV4MPEG2", sizeof(magic)) == 0)
    {
        s->is_y4m = 1;
        s->rpos += (size_t)sizeof(magic);

        memcpy(s->lbuf, "YUV4MPEG2", sizeof(magic));
        pr = read_line_rest(s, sizeof(magic));
        if (pr != STREAM_OK)
        {
            if (pr == STREAM_EOF)
                stream_set_err(s, "corrupt Y4M header: unexpected EOF");
            snprintf(err, errsz, "%s", s->err);
            stream_input_close(s);
            return STREAM_ERROR;
        }
        if (parse_y4m_header(s, &s->geo) != STREAM_OK)
        {
            snprintf(err, errsz, "%s", s->err);
            stream_input_close(s);
            return STREAM_ERROR;
        }
        s->geo.is_y4m = 1;
    }
    else if (pr == STREAM_ERROR)
    {
        snprintf(err, errsz, "%s", s->err);
        stream_input_close(s);
        return STREAM_ERROR;
    }
    /* pr == STREAM_EOF (stream shorter than the magic): treat as raw; the
     * frame reader reports the truncation/EOF precisely. */

    *geo = s->geo;
    *out = s;
    return STREAM_OK;
}

static int read_y4m_marker(stream_input_t *s)
{
    int r = read_line_rest(s, 0);
    if (r == STREAM_EOF)
        return STREAM_EOF;
    if (r != STREAM_OK)
        return STREAM_ERROR;

    if (strncmp(s->lbuf, "FRAME", 5) != 0 ||
        (s->lbuf[5] != '\0' && s->lbuf[5] != ' ' && s->lbuf[5] != '\t'))
    {
        stream_set_err(s, "expected a FRAME marker, got '%.64s'", s->lbuf);
        return STREAM_ERROR;
    }
    /* Everything after "FRAME" is a variable length label up to the newline
     * and is intentionally ignored. */
    return STREAM_OK;
}

static int read_sample_row8(stream_input_t *s, uint8_t *row, int width)
{
    return sb_read_exact(s, row, (size_t)width);
}

static int read_sample_row10(stream_input_t *s, uint8_t *row, int width)
{
    int j;
    for (j = 0; j < width; j++)
    {
        unsigned char lo, hi;
        unsigned v;
        int r = sb_read_exact(s, &lo, 1);
        if (r != STREAM_OK)
            return r;
        r = sb_read_exact(s, &hi, 1);
        if (r != STREAM_OK)
            return r;
        v = (unsigned)lo | ((unsigned)hi << 8);   /* little endian */
        row[j] = (uint8_t)((v + 2u) >> 2);        /* 10-bit -> 8-bit, rounded */
    }
    return STREAM_OK;
}

int stream_input_read_frame(stream_input_t *s, void *dst_yuv,
                            const stream_geo_t *geo)
{
    yuv_frame_t *f = (yuv_frame_t *)dst_yuv;
    int w = geo->width;
    int h = geo->height;
    int cw = w >> 1;                 /* only 4:2:0 is supported */
    int ch = h >> 1;
    int tenbit = (geo->input_bitdepth == 10);
    int i, r;

    if (s == NULL || f == NULL || geo == NULL)
        return STREAM_ERROR;
    if (geo->subsample != 420 || w <= 0 || h <= 0 || (w & 1) || (h & 1))
    {
        stream_set_err(s, "stream input only supports progressive 4:2:0 frames");
        return STREAM_ERROR;
    }
    if (geo->input_bitdepth != 8 && geo->input_bitdepth != 10)
    {
        stream_set_err(s, "unsupported input bitdepth %d (only 8 and 10)",
                       geo->input_bitdepth);
        return STREAM_ERROR;
    }

    if (s->is_y4m)
    {
        r = read_y4m_marker(s);
        if (r != STREAM_OK)
            return r;
    }

    for (i = 0; i < h; i++)
    {
        uint8_t *row = f->y + (size_t)i * f->stride_y;
        r = tenbit ? read_sample_row10(s, row, w) : read_sample_row8(s, row, w);
        if (r != STREAM_OK)
            return r;
    }
    for (i = 0; i < ch; i++)
    {
        uint8_t *row = f->u + (size_t)i * f->stride_c;
        r = tenbit ? read_sample_row10(s, row, cw) : read_sample_row8(s, row, cw);
        if (r != STREAM_OK)
            return r;
    }
    for (i = 0; i < ch; i++)
    {
        uint8_t *row = f->v + (size_t)i * f->stride_c;
        r = tenbit ? read_sample_row10(s, row, cw) : read_sample_row8(s, row, cw);
        if (r != STREAM_OK)
            return r;
    }

    return STREAM_OK;
}

void stream_input_close(stream_input_t *s)
{
    if (s == NULL)
        return;
    if (s->owns_fd && s->fd >= 0)
        close(s->fd);
    free(s);
}

const char *stream_window_error(const stream_window_t *w)
{
    return w ? w->err : "";
}

int stream_window_capacity(const stream_window_t *w)
{
    return w ? w->cap : 0;
}

int stream_window_create(stream_window_t **out, const char *path,
                        stream_geo_t *geo, int num_reorder_pics,
                        char *err, size_t errsz)
{
    stream_window_t *w;
    stream_geo_t g;
    int i;

    if (out == NULL || geo == NULL)
    {
        if (err && errsz)
            snprintf(err, errsz, "stream_window_create: bad arguments");
        return STREAM_ERROR;
    }
    if (err && errsz)
        err[0] = '\0';

    /* The task supports the dyadic reorder depths 0,1,3,7,15. */
    if (num_reorder_pics < 0 || num_reorder_pics > 15)
    {
        snprintf(err, errsz,
                 "num_reorder_pics=%d not supported by stream input (allowed: 0,1,3,7,15)",
                 num_reorder_pics);
        return STREAM_ERROR;
    }
    if (geo->subsample != 420)
    {
        snprintf(err, errsz, "stream input only supports 4:2:0");
        return STREAM_ERROR;
    }

    w = (stream_window_t *)calloc(1, sizeof(*w));
    if (w == NULL)
    {
        snprintf(err, errsz, "out of memory for reorder window");
        return STREAM_ERROR;
    }
    w->cap = num_reorder_pics + 2;
    w->slot = (yuv_frame_t *)calloc((size_t)w->cap, sizeof(yuv_frame_t));
    if (w->slot == NULL)
    {
        snprintf(err, errsz, "out of memory for input frames");
        free(w);
        return STREAM_ERROR;
    }

    g = *geo;
    if (stream_input_open(&w->in, path, &g, w->err, sizeof(w->err)) != STREAM_OK)
    {
        snprintf(err, errsz, "%s", w->err);
        free(w->slot);
        free(w);
        return STREAM_ERROR;
    }
    *geo = g;

    for (i = 0; i < w->cap; i++)
    {
        /* Pool frames always hold normalized 8-bit samples; 10-bit sources are
         * converted while reading. */
        create_yuv_frame_lbd(&w->slot[i], g.width, g.height, g.subsample,
                             0, 0, 8, 8);
    }

    *out = w;
    return STREAM_OK;
}

static int window_ensure(stream_window_t *w, int rel)
{
    while (w->next_rel <= rel)
    {
        int idx;
        int r;
        if (w->eof)
            return STREAM_EOF;
        idx = w->next_rel % w->cap;
        r = stream_input_read_frame(w->in, &w->slot[idx], &w->in->geo);
        if (r == STREAM_EOF)
        {
            w->eof = 1;
            return STREAM_EOF;
        }
        if (r != STREAM_OK)
        {
            snprintf(w->err, sizeof(w->err), "%s", stream_input_error(w->in));
            return STREAM_ERROR;
        }
        w->next_rel++;
    }
    return STREAM_OK;
}

int stream_window_skip(stream_window_t *w, int count)
{
    int i;
    if (w == NULL || count < 0)
        return STREAM_ERROR;

    /* Skipped frames are read and discarded through one pool slot; the ring
     * numbering for the encoded segment starts at zero afterwards. */
    for (i = 0; i < count; i++)
    {
        int r = stream_input_read_frame(w->in, &w->slot[0], &w->in->geo);
        if (r == STREAM_EOF)
        {
            snprintf(w->err, sizeof(w->err),
                     "not enough complete input frames for -skip %d", count);
            return STREAM_ERROR;
        }
        if (r != STREAM_OK)
        {
            snprintf(w->err, sizeof(w->err), "%s", stream_input_error(w->in));
            return STREAM_ERROR;
        }
    }
    w->next_rel = 0;
    w->eof = 0;
    return STREAM_OK;
}

int stream_window_fetch(stream_window_t *w, int rel, void *dst_yuv)
{
    yuv_frame_t *dst = (yuv_frame_t *)dst_yuv;
    yuv_frame_t *src;
    int r, i;

    if (w == NULL || dst == NULL || rel < 0)
        return STREAM_ERROR;

    r = window_ensure(w, rel);
    if (r != STREAM_OK)
        return r;

    src = &w->slot[rel % w->cap];
    for (i = 0; i < src->height; i++)
    {
        memcpy(dst->y + (size_t)i * dst->stride_y,
               src->y + (size_t)i * src->stride_y, (size_t)src->width);
    }
    if (src->subsample != 400)
    {
        int ch = src->height >> src->sub;
        int cw = src->width >> src->sub;
        for (i = 0; i < ch; i++)
        {
            memcpy(dst->u + (size_t)i * dst->stride_c,
                   src->u + (size_t)i * src->stride_c, (size_t)cw);
            memcpy(dst->v + (size_t)i * dst->stride_c,
                   src->v + (size_t)i * src->stride_c, (size_t)cw);
        }
    }
    return STREAM_OK;
}

int stream_window_probe(stream_window_t *w, int rel)
{
    if (w == NULL || rel < 0)
        return STREAM_ERROR;
    return window_ensure(w, rel);
}

void stream_window_destroy(stream_window_t *w)
{
    int i;
    if (w == NULL)
        return;
    if (w->slot != NULL)
    {
        for (i = 0; i < w->cap; i++)
            close_yuv_frame_lbd(&w->slot[i]);
        free(w->slot);
    }
    if (w->in != NULL)
        stream_input_close(w->in);
    free(w);
}

/* ---- schedule oracle (mirrors enc/mainenc.c's loop) ---------------------- */

static int stream_log2i(int x)
{
    int n = 0;
    while (x > 1)
    {
        x >>= 1;
        n++;
    }
    return n;
}

int stream_schedule_sequence(int n, int M, int num_reorder_pics, int dyadic,
                            int *seq, int max_seq)
{
    static const int cd1[1] = {0};
    static const int cd2[2] = {1, 0};
    static const int cd4[4] = {3, 1, 0, 2};
    static const int cd8[8] = {7, 3, 1, 5, 0, 2, 4, 6};
    static const int cd16[16] = {15, 7, 3, 11, 1, 5, 9, 13, 0, 2, 4, 6, 8, 10, 12, 14};
    const int *cd[5] = {cd1, cd2, cd4, cd8, cd16};
    int sg = num_reorder_pics + 1 > 1 ? num_reorder_pics + 1 : 1;
    int a = 0;
    int count = 0;

    if (seq == NULL || max_seq <= 0 || n <= 0)
        return 0;

    while (a < n)
    {
        int k;
        for (k = 0; k < sg; k++)
        {
            int off;
            int rel;
            if (dyadic && sg > 1)
                off = cd[stream_log2i(sg)][k] - sg + 1;
            else
                off = (k == 0) ? 0 : (k - sg);
            rel = a + off;
            if (rel < 0)
                continue;
            if (rel >= M)
                return count;       /* clean EOF at the next anchor */
            if (count < max_seq)
                seq[count] = rel;
            count++;
        }

        if (sg >= 2)
        {
            int range_done = (a + sg >= n);
            int next_missing = (!range_done) && (a + sg >= M);
            if (range_done || next_missing)
                sg = 1;             /* upstream tail: revert to PPP */
        }
        a += sg;
    }
    return count;
}
