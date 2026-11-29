/*
    Streaming fragmented-MP4 reader. See mp4d_stream.h for the public contract.

    The initialization segment (ftyp/moov with mvex/trex) is parsed with the
    existing MP4D_open() demuxer so track and codec configuration handling is
    reused verbatim; only the fragmented side (moof/traf/tfhd/tfdt/trun and
    mdat payload dispatch) is implemented here, as a push parser that never
    retains more than the init config, one moof and one sample.
*/
#include "mp4d_stream.h"
#include "minimp4.h"

#include <stdlib.h>
#include <string.h>

#define ST_OK 0
#define ST_FAIL (-1)

#define ST_STATE_INIT 0
#define ST_STATE_MEDIA 1
#define ST_STATE_FINISHED 2
#define ST_STATE_FAILED 3

#define ST_FOURCC(a, b, c, d) (((uint32_t)(a) << 24) | ((uint32_t)(b) << 16) | \
                               ((uint32_t)(c) << 8) | (uint32_t)(d))

#define ST_BOX_FTYP ST_FOURCC('f', 't', 'y', 'p')
#define ST_BOX_MOOV ST_FOURCC('m', 'o', 'o', 'v')
#define ST_BOX_MVEX ST_FOURCC('m', 'v', 'e', 'x')
#define ST_BOX_TREX ST_FOURCC('t', 'r', 'e', 'x')
#define ST_BOX_TRAK ST_FOURCC('t', 'r', 'a', 'k')
#define ST_BOX_TKHD ST_FOURCC('t', 'k', 'h', 'd')
#define ST_BOX_MOOF ST_FOURCC('m', 'o', 'o', 'f')
#define ST_BOX_MFHD ST_FOURCC('m', 'f', 'h', 'd')
#define ST_BOX_TRAF ST_FOURCC('t', 'r', 'a', 'f')
#define ST_BOX_TFHD ST_FOURCC('t', 'f', 'h', 'd')
#define ST_BOX_TFDT ST_FOURCC('t', 'f', 'd', 't')
#define ST_BOX_TRUN ST_FOURCC('t', 'r', 'u', 'n')
#define ST_BOX_MDAT ST_FOURCC('m', 'd', 'a', 't')
#define ST_BOX_FREE ST_FOURCC('f', 'r', 'e', 'e')
#define ST_BOX_SKIP ST_FOURCC('s', 'k', 'i', 'p')
#define ST_BOX_UUID ST_FOURCC('u', 'u', 'i', 'd')

#define ST_MAX_DEPTH 16

/* tfhd flags */
#define TFHD_BASE_DATA_OFFSET_PRESENT         0x000001u
#define TFHD_SAMPLE_DESCRIPTION_INDEX_PRESENT 0x000002u
#define TFHD_DEFAULT_SAMPLE_DURATION_PRESENT   0x000008u
#define TFHD_DEFAULT_SAMPLE_SIZE_PRESENT       0x000010u
#define TFHD_DEFAULT_SAMPLE_FLAGS_PRESENT      0x000020u
#define TFHD_DEFAULT_BASE_IS_MOOF              0x020000u
#define TFHD_DURATION_IS_EMPTY                 0x010000u
#define TFHD_KNOWN_FLAGS (TFHD_BASE_DATA_OFFSET_PRESENT | TFHD_SAMPLE_DESCRIPTION_INDEX_PRESENT | \
                          TFHD_DEFAULT_SAMPLE_DURATION_PRESENT | TFHD_DEFAULT_SAMPLE_SIZE_PRESENT | \
                          TFHD_DEFAULT_SAMPLE_FLAGS_PRESENT | TFHD_DEFAULT_BASE_IS_MOOF | \
                          TFHD_DURATION_IS_EMPTY)

/* trun flags */
#define TRUN_DATA_OFFSET_PRESENT         0x000001u
#define TRUN_FIRST_SAMPLE_FLAGS_PRESENT  0x000004u
#define TRUN_SAMPLE_DURATION_PRESENT     0x000100u
#define TRUN_SAMPLE_SIZE_PRESENT         0x000200u
#define TRUN_SAMPLE_FLAGS_PRESENT        0x000400u
#define TRUN_SAMPLE_COMPOSITION_PRESENT  0x000800u
#define TRUN_KNOWN_FLAGS (TRUN_DATA_OFFSET_PRESENT | TRUN_FIRST_SAMPLE_FLAGS_PRESENT | \
                          TRUN_SAMPLE_DURATION_PRESENT | TRUN_SAMPLE_SIZE_PRESENT | \
                          TRUN_SAMPLE_FLAGS_PRESENT | TRUN_SAMPLE_COMPOSITION_PRESENT)

typedef struct
{
    unsigned char *data;
    size_t used;
    size_t cap;
} st_buf_t;

typedef struct
{
    uint32_t track_id;
    uint32_t timescale;
    uint64_t next_dts;                 /* decode end of the previous fragment */
    uint32_t trex_duration;
    uint32_t trex_size;
    uint32_t trex_flags;
} st_track_t;

/* One fully resolved sample of one trun. */
typedef struct
{
    uint32_t track_idx;
    uint64_t start;                    /* absolute file offset of payload */
    uint64_t dts;
    uint32_t duration;
    uint32_t size;
    uint32_t flags;
    int64_t  ctts;
} st_run_t;

typedef struct
{
    uint32_t track_idx;
    uint64_t tfdt;
    int has_tfdt;
    uint32_t run_first;               /* first index in the flat run array */
    uint32_t run_count;
} st_frag_t;

struct MP4D_stream
{
    MP4D_stream_cb cb;
    void *token;
    size_t limit;

    int state;

    st_buf_t buf;                     /* generic input FIFO */
    st_buf_t initbuf;                 /* retained ftyp/moov bytes */
    st_buf_t moofbuf;                 /* retained bytes of the moof in flight */
    st_buf_t sample;                  /* one reassembled sample */

    int saw_ftyp;

    MP4D_demux_t d;
    st_track_t *tracks;
    uint32_t track_count;

    /* current fragment description */
    st_run_t *runs;
    uint32_t run_count;
    uint32_t run_cap;
    st_frag_t *frags;
    uint32_t frag_count;
    uint32_t frag_cap;
    uint32_t *order;                  /* run indices sorted by start address */

    int have_moof;                    /* a complete validated moof, awaiting mdat */
    uint64_t moof_start;              /* absolute offset of the moof box */
    uint64_t moof_need;               /* moof bytes still to collect */
    uint64_t stream_pos;              /* absolute offset of buf.data[0] */

    /* mdat consumption state */
    int have_mdat;
    uint64_t mdat_payload_start;
    uint64_t mdat_payload_end;
    uint64_t mdat_tail;               /* payload bytes after the last run */
    uint64_t cursor;                  /* next absolute byte to consume */
    uint32_t cur_run;

    uint64_t skip_remaining;          /* unknown top-level box drain */
};

/* ---------------------------------------------------------------------- */
/* small helpers                                                          */
/* ---------------------------------------------------------------------- */

static int st_buf_reserve(st_buf_t *b, size_t need, size_t limit)
{
    size_t ncap;
    unsigned char *p;
    if (need > limit)
        return ST_FAIL;
    if (b->cap >= need)
        return ST_OK;
    ncap = b->cap ? b->cap : 64;
    while (ncap < need)
    {
        if (ncap > limit / 2)
        {
            ncap = need;
            break;
        }
        ncap *= 2;
    }
    if (ncap > limit || ncap < need)
        return ST_FAIL;
    p = (unsigned char *)realloc(b->data, ncap);
    if (!p)
        return ST_FAIL;
    b->data = p;
    b->cap = ncap;
    return ST_OK;
}

static void st_buf_consume(st_buf_t *b, size_t n)
{
    if (n >= b->used)
    {
        b->used = 0;
        return;
    }
    memmove(b->data, b->data + n, b->used - n);
    b->used -= n;
}

static int st_buf_append(st_buf_t *dst, const unsigned char *p, size_t n, size_t limit)
{
    if (st_buf_reserve(dst, dst->used + n, limit) != ST_OK)
        return ST_FAIL;
    memcpy(dst->data + dst->used, p, n);
    dst->used += n;
    return ST_OK;
}

static uint32_t rd_be32(const unsigned char *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}

static uint64_t rd_be64(const unsigned char *p)
{
    return ((uint64_t)rd_be32(p) << 32) | rd_be32(p + 4);
}

static int64_t rd_be32_signed(const unsigned char *p)
{
    return (int32_t)rd_be32(p);
}

/* Parse a box header inside a fixed buffer.
   Returns header length (8 or 16), 0 when more bytes are needed, -1 on error. */
static int box_header_in_buf(const unsigned char *p, size_t n,
                             uint32_t *type, uint64_t *size)
{
    uint32_t size32;
    if (n < 8)
        return 0;
    size32 = rd_be32(p);
    *type = rd_be32(p + 4);
    if (size32 == 1)
    {
        uint64_t big;
        if (n < 16)
            return 0;
        big = rd_be64(p + 8);
        if (big < 16)
            return -1;
        *size = big;
        return 16;
    }
    if (size32 < 8)          /* 0 means "to EOF": unsupported; 2..7 invalid */
        return -1;
    *size = size32;
    return 8;
}

static int st_fail(MP4D_stream_t *st)
{
    st->state = ST_STATE_FAILED;
    return ST_FAIL;
}

/* MP4D_open() read callback over a contiguous memory buffer. */
typedef struct
{
    const unsigned char *data;
    size_t size;
} st_memsrc_t;

static int st_mem_read(int64_t off, void *buffer, size_t size, void *token)
{
    st_memsrc_t *m = (st_memsrc_t *)token;
    if (off < 0 || (uint64_t)off > m->size || size > m->size - (size_t)off)
        return 1;
    memcpy(buffer, m->data + off, size);
    return 0;
}

/* ---------------------------------------------------------------------- */
/* initialization segment: track ids and trex defaults                    */
/* ---------------------------------------------------------------------- */

/* Find tkhd in the immediate children of a trak box and read its track_ID. */
static int find_trak_track_id(const unsigned char *trak, size_t trak_size,
                              uint32_t *track_id)
{
    size_t pos = 8;
    int found = 0;
    while (pos + 8 <= trak_size)
    {
        uint32_t type;
        uint64_t bsize;
        int hlen = box_header_in_buf(trak + pos, trak_size - pos, &type, &bsize);
        if (hlen <= 0 || bsize > trak_size - pos)
            return ST_FAIL;
        if (type == ST_BOX_TKHD)
        {
            uint32_t version;
            if (bsize < 12)
                return ST_FAIL;
            version = rd_be32(trak + pos + hlen) >> 24;
            if (version > 1)
                return ST_FAIL;
            if (version == 1)
            {
                /* creation(8) + modification(8), then track_ID */
                if (bsize < (uint64_t)hlen + 4 + 20)
                    return ST_FAIL;
                *track_id = rd_be32(trak + pos + hlen + 20);
            } else
            {
                /* creation(4) + modification(4), then track_ID */
                if (bsize < (uint64_t)hlen + 4 + 12)
                    return ST_FAIL;
                *track_id = rd_be32(trak + pos + hlen + 12);
            }
            found = 1;
            break;
        }
        pos += (size_t)bsize;
    }
    return found ? ST_OK : ST_FAIL;
}

static int scan_trak_ids(const unsigned char *p, size_t start, size_t end,
                         int depth, uint32_t *ids, uint32_t *count, uint32_t cap)
{
    size_t pos = start;
    if (depth > ST_MAX_DEPTH)
        return ST_FAIL;
    while (pos + 8 <= end)
    {
        uint32_t type;
        uint64_t bsize;
        int hlen = box_header_in_buf(p + pos, end - pos, &type, &bsize);
        if (hlen <= 0 || bsize > end - pos)
            return ST_FAIL;
        if (type == ST_BOX_TRAK)
        {
            uint32_t id;
            if (*count >= cap || find_trak_track_id(p + pos, (size_t)bsize, &id) != ST_OK)
                return ST_FAIL;
            if (id == 0)
                return ST_FAIL;
            ids[(*count)++] = id;
        } else if (type == ST_BOX_MOOV)
        {
            if (scan_trak_ids(p, pos + hlen, pos + (size_t)bsize, depth + 1,
                              ids, count, cap) != ST_OK)
                return ST_FAIL;
        }
        pos += (size_t)bsize;
    }
    return pos == end ? ST_OK : ST_FAIL;
}

typedef struct
{
    uint32_t track_id;
    uint32_t desc_index;
    uint32_t duration;
    uint32_t size;
    uint32_t flags;
} st_trex_t;

#define ST_BOX_STSD ST_FOURCC('s', 't', 's', 'd')

static int stsd_is_container(uint32_t type)
{
    /* stsd itself is handled directly: its sample entries follow an 8-byte
       FullBox prefix, so it must not be walked as an ordinary container. */
    return type == ST_BOX_MOOV || type == ST_BOX_TRAK ||
           type == ST_FOURCC('m', 'd', 'i', 'a') ||
           type == ST_FOURCC('m', 'i', 'n', 'f') ||
           type == ST_FOURCC('s', 't', 'b', 'l');
}

/* Every track must carry exactly one sample description. stsd is a FullBox
   whose first payload u32 after version/flags is the entry count. Counts the
   stsd boxes and rejects any entry count other than one. Only known container
   boxes are descended into, so codec payload bytes are never misread as boxes. */
static int scan_stsd_single(const unsigned char *p, size_t start, size_t end,
                            int depth, uint32_t *stsd_count)
{
    size_t pos = start;
    if (depth > ST_MAX_DEPTH)
        return ST_FAIL;
    while (pos + 8 <= end)
    {
        uint32_t type;
        uint64_t bsize;
        int hlen = box_header_in_buf(p + pos, end - pos, &type, &bsize);
        if (hlen <= 0 || bsize > end - pos)
            return ST_FAIL;
        if (type == ST_BOX_STSD)
        {
            if (bsize < (uint64_t)hlen + 8 || rd_be32(p + pos + hlen + 4) != 1)
                return ST_FAIL;
            (*stsd_count)++;
        }
        if (stsd_is_container(type) &&
            scan_stsd_single(p, pos + hlen, pos + (size_t)bsize,
                             depth + 1, stsd_count) != ST_OK)
            return ST_FAIL;
        pos += (size_t)bsize;
    }
    return pos == end ? ST_OK : ST_FAIL;
}
static int scan_trex(const unsigned char *p, size_t start, size_t end,
                     int depth, st_trex_t *out, uint32_t *count, uint32_t cap)
{
    size_t pos = start;
    if (depth > ST_MAX_DEPTH)
        return ST_FAIL;
    while (pos + 8 <= end)
    {
        uint32_t type;
        uint64_t bsize;
        int hlen = box_header_in_buf(p + pos, end - pos, &type, &bsize);
        if (hlen <= 0 || bsize > end - pos)
            return ST_FAIL;
        if (type == ST_BOX_TREX)
        {
            const unsigned char *q = p + pos + hlen;
            size_t left = (size_t)bsize - hlen;
            if (*count >= cap || left < 24)
                return ST_FAIL;
            if ((rd_be32(q) >> 24) != 0)
                return ST_FAIL;
            out[*count].track_id = rd_be32(q + 4);
            out[*count].desc_index = rd_be32(q + 8);
            out[*count].duration = rd_be32(q + 12);
            out[*count].size = rd_be32(q + 16);
            out[*count].flags = rd_be32(q + 20);
            if (out[*count].track_id == 0)
                return ST_FAIL;
            (*count)++;
        } else if (type == ST_BOX_MVEX)
        {
            if (scan_trex(p, pos + hlen, pos + (size_t)bsize, depth + 1,
                          out, count, cap) != ST_OK)
                return ST_FAIL;
        }
        pos += (size_t)bsize;
    }
    return pos == end ? ST_OK : ST_FAIL;
}

static int find_box(const unsigned char *p, size_t start, size_t end,
                    uint32_t want, size_t *box_pos, size_t *box_size)
{
    size_t pos = start;
    while (pos + 8 <= end)
    {
        uint32_t type;
        uint64_t bsize;
        int hlen = box_header_in_buf(p + pos, end - pos, &type, &bsize);
        if (hlen <= 0 || bsize > end - pos)
            return ST_FAIL;
        if (type == want)
        {
            *box_pos = pos;
            *box_size = (size_t)bsize;
            return ST_OK;
        }
        if (type == ST_BOX_MOOV)
        {
            if (find_box(p, pos + hlen, pos + (size_t)bsize, want,
                         box_pos, box_size) == ST_OK)
                return ST_OK;
        }
        pos += (size_t)bsize;
    }
    return ST_FAIL;
}

static int publish_init(MP4D_stream_t *st, size_t segment_size)
{
    st_memsrc_t mem;
    MP4D_demux_t d;
    uint32_t *ids = NULL;
    st_trex_t *trex = NULL;
    uint32_t id_count = 0, trex_count = 0, i, j;
    int rc = ST_FAIL;

    mem.data = st->initbuf.data;
    mem.size = segment_size;
    memset(&d, 0, sizeof(d));
    if (!MP4D_open(&d, st_mem_read, &mem, (int64_t)segment_size))
        goto out;
    if (d.track_count == 0)
        goto out;

    ids = (uint32_t *)malloc((size_t)d.track_count * sizeof(uint32_t));
    trex = (st_trex_t *)malloc((size_t)d.track_count * sizeof(st_trex_t));
    if (!ids || !trex)
        goto out;

    if (scan_trak_ids(mem.data, 0, mem.size, 0, ids, &id_count,
                      (uint32_t)d.track_count) != ST_OK ||
        id_count != (uint32_t)d.track_count)
        goto out;

    {
        size_t mvex_pos, mvex_size;
        uint32_t stsd_count = 0;
        if (find_box(mem.data, 0, mem.size, ST_BOX_MVEX, &mvex_pos, &mvex_size) != ST_OK)
            goto out;
        if (scan_trex(mem.data, mvex_pos + 8, mvex_pos + mvex_size, 0,
                      trex, &trex_count, (uint32_t)d.track_count) != ST_OK ||
            trex_count != (uint32_t)d.track_count)
            goto out;
        /* one sample description per track */
        if (scan_stsd_single(mem.data, 0, mem.size, 0, &stsd_count) != ST_OK ||
            stsd_count != d.track_count)
            goto out;
    }

    st->tracks = (st_track_t *)calloc(d.track_count, sizeof(st_track_t));
    if (!st->tracks)
        goto out;
    st->track_count = d.track_count;
    for (i = 0; i < st->track_count; i++)
    {
        if (d.track[i].timescale == 0)
            goto out;
        for (j = 0; j < id_count; j++)
        {
            if (ids[j] == ids[i] && j != i)
                goto out;       /* duplicate track ids */
        }
        st->tracks[i].track_id = ids[i];
        st->tracks[i].timescale = d.track[i].timescale;
        for (j = 0; j < trex_count; j++)
        {
            if (trex[j].track_id == ids[i])
                break;
        }
        if (j == trex_count || trex[j].desc_index != 1)
            goto out;           /* missing trex or non-1 sample description */
        st->tracks[i].trex_duration = trex[j].duration;
        st->tracks[i].trex_size = trex[j].size;
        st->tracks[i].trex_flags = trex[j].flags;
    }

    st->d = d;                  /* publish */
    memset(&d, 0, sizeof(d));   /* avoid double free in cleanup */
    rc = ST_OK;

out:
    if (rc != ST_OK)
    {
        MP4D_close(&d);
        free(st->tracks);
        st->tracks = NULL;
        st->track_count = 0;
    }
    free(ids);
    free(trex);
    return rc;
}

/* Walk complete top-level boxes accumulated in initbuf, compacting handled
   boxes out of the front. On successfully publishing moov the stream switches
   to media state; any trailing bytes (the next top-level box) are moved into
   the media FIFO. */
static int process_init(MP4D_stream_t *st)
{
    while (st->initbuf.used >= 8)
    {
        uint32_t type;
        uint64_t bsize;
        size_t tail;
        int hlen = box_header_in_buf(st->initbuf.data, st->initbuf.used,
                                     &type, &bsize);
        if (hlen == 0)
            return ST_OK;                       /* header still incomplete */
        if (hlen < 0)
            return ST_FAIL;
        if (bsize > st->initbuf.used)
            return ST_OK;                       /* body still streaming in */
        tail = st->initbuf.used - (size_t)bsize;

        if (type == ST_BOX_FTYP)
        {
            if (st->saw_ftyp)
                return ST_FAIL;
            st->saw_ftyp = 1;
        } else if (type == ST_BOX_MOOV)
        {
            size_t segment_size = st->initbuf.used - tail;
            if (!st->saw_ftyp)
                return ST_FAIL;
            if (publish_init(st, segment_size) != ST_OK)
                return ST_FAIL;
            st->state = ST_STATE_MEDIA;
            if (tail)
            {
                if (st_buf_append(&st->buf, st->initbuf.data + (size_t)bsize,
                                  tail, st->limit) != ST_OK)
                    return ST_FAIL;
                st->stream_pos -= tail;         /* absolute offset of buf front */
            }
            st->initbuf.used = 0;
            return ST_OK;
        } else if (type != ST_BOX_FREE && type != ST_BOX_SKIP &&
                   type != ST_BOX_UUID)
        {
            return ST_FAIL;
        }
        memmove(st->initbuf.data, st->initbuf.data + (size_t)bsize, tail);
        st->initbuf.used = tail;
    }
    return ST_OK;
}

/* ---------------------------------------------------------------------- */
/* moof parsing                                                           */
/* ---------------------------------------------------------------------- */

typedef struct
{
    MP4D_stream_t *st;

    /* traf being collected */
    int have_tfhd;
    int have_tfdt;
    uint32_t traf_track_idx;
    uint32_t tf_default_duration;
    uint32_t tf_default_size;
    uint32_t tf_default_flags;
    int tf_has_default_duration;
    int tf_has_default_size;
    int tf_has_default_flags;
    uint64_t base;
    uint64_t tfdt;
    uint32_t traf_run_first;
    uint32_t traf_run_count;
} moof_ctx_t;

static int find_track_idx(MP4D_stream_t *st, uint32_t track_id)
{
    uint32_t i;
    for (i = 0; i < st->track_count; i++)
        if (st->tracks[i].track_id == track_id)
            return (int)i;
    return -1;
}

static int runs_reserve(MP4D_stream_t *st, uint32_t extra)
{
    uint32_t ncap;
    st_run_t *p;
    if (extra <= st->run_cap - st->run_count)
        return ST_OK;
    if (st->run_count > UINT32_MAX - extra)
        return ST_FAIL;
    ncap = st->run_cap ? st->run_cap : (extra < 8 ? 8 : extra);
    while (ncap < st->run_count + extra)
    {
        if (ncap > UINT32_MAX / 2)
            return ST_FAIL;
        ncap *= 2;
    }
    if ((size_t)ncap * sizeof(st_run_t) > st->limit)
        return ST_FAIL;
    p = (st_run_t *)realloc(st->runs, (size_t)ncap * sizeof(st_run_t));
    if (!p)
        return ST_FAIL;
    st->runs = p;
    st->run_cap = ncap;
    return ST_OK;
}

static int parse_trun(moof_ctx_t *c, const unsigned char *p, size_t box_size,
                      size_t hlen, uint64_t *cursor, int *cursor_valid)
{
    MP4D_stream_t *st = c->st;
    st_track_t *tr;
    uint32_t version, flags, sample_count, i;
    const unsigned char *q = p + hlen;
    size_t left = box_size - hlen;
    int has_data_offset = 0;
    int32_t data_offset = 0;
    uint32_t first_sample_flags = 0;
    unsigned entry_words;
    uint64_t run_dts;

    if (left < 8)
        return ST_FAIL;
    version = rd_be32(q) >> 24;
    flags = rd_be32(q) & 0xFFFFFFu;
    q += 4;
    left -= 4;
    if (version > 1 || (flags & ~TRUN_KNOWN_FLAGS))
        return ST_FAIL;
    sample_count = rd_be32(q);
    q += 4;
    left -= 4;
    if (sample_count == 0)
        return ST_FAIL;

    if (flags & TRUN_DATA_OFFSET_PRESENT)
    {
        if (left < 4)
            return ST_FAIL;
        data_offset = (int32_t)rd_be32(q);
        has_data_offset = 1;
        q += 4;
        left -= 4;
    }
    if (flags & TRUN_FIRST_SAMPLE_FLAGS_PRESENT)
    {
        if (left < 4)
            return ST_FAIL;
        first_sample_flags = rd_be32(q);
        q += 4;
        left -= 4;
        /* first_sample_flags may not share a run carrying per-sample flags */
        if (flags & TRUN_SAMPLE_FLAGS_PRESENT)
            return ST_FAIL;
    }

    entry_words = (!!(flags & TRUN_SAMPLE_DURATION_PRESENT) +
                   !!(flags & TRUN_SAMPLE_SIZE_PRESENT) +
                   !!(flags & TRUN_SAMPLE_FLAGS_PRESENT) +
                   !!(flags & TRUN_SAMPLE_COMPOSITION_PRESENT));
    if (entry_words)
    {
        /* overflow-safe: sample_count*per > left  <=>  sample_count > left/per */
        size_t per = (size_t)entry_words * 4u;
        if (per > left || sample_count > left / per)
            return ST_FAIL;
    }

    if (runs_reserve(st, sample_count) != ST_OK)
        return ST_FAIL;

    tr = &st->tracks[c->traf_track_idx];
    if (has_data_offset)
    {
        if (data_offset < 0)
        {
            uint64_t mag = (uint64_t)(-(int64_t)data_offset);
            if (mag > c->base)
                return ST_FAIL;
            *cursor = c->base - mag;
        } else
        {
            if (c->base > UINT64_MAX - (uint64_t)data_offset)
                return ST_FAIL;
            *cursor = c->base + (uint64_t)data_offset;
        }
    } else
    {
        /* no data_offset: continue at the previous run's end. The first run
           of a traf has no previous run, so this is unsupported addressing. */
        if (!*cursor_valid)
            return ST_FAIL;
    }
    *cursor_valid = 1;

    run_dts = c->tfdt;
    for (i = 0; i < sample_count; i++)
    {
        st_run_t *r;
        uint32_t duration, size, sflags;
        int64_t ctts = 0;

        duration = (flags & TRUN_SAMPLE_DURATION_PRESENT) ? rd_be32(q) :
                   c->tf_has_default_duration ? c->tf_default_duration :
                   tr->trex_duration;
        if (flags & TRUN_SAMPLE_DURATION_PRESENT) q += 4;

        size = (flags & TRUN_SAMPLE_SIZE_PRESENT) ? rd_be32(q) :
               c->tf_has_default_size ? c->tf_default_size :
               tr->trex_size;
        if (flags & TRUN_SAMPLE_SIZE_PRESENT) q += 4;

        if (flags & TRUN_SAMPLE_FLAGS_PRESENT)
        {
            sflags = rd_be32(q);
            q += 4;
        } else if (i == 0 && (flags & TRUN_FIRST_SAMPLE_FLAGS_PRESENT))
        {
            sflags = first_sample_flags;
        } else
        {
            sflags = c->tf_has_default_flags ? c->tf_default_flags :
                     tr->trex_flags;
        }

        if (flags & TRUN_SAMPLE_COMPOSITION_PRESENT)
        {
            if (version == 1)
                ctts = rd_be32_signed(q);
            else
                ctts = (int64_t)(uint64_t)rd_be32(q);   /* v0 is unsigned */
            q += 4;
        }

        if (size == 0 || *cursor > UINT64_MAX - size)
            return ST_FAIL;

        r = &st->runs[st->run_count++];
        r->track_idx = c->traf_track_idx;
        r->start = *cursor;
        r->dts = run_dts;
        r->duration = duration;
        r->size = size;
        r->flags = sflags;
        r->ctts = ctts;

        *cursor += size;
        if (run_dts > UINT64_MAX - duration)
            return ST_FAIL;
        run_dts += duration;
        c->traf_run_count++;
    }
    return ST_OK;
}

static int parse_traf_children(moof_ctx_t *c, const unsigned char *p,
                               size_t start, size_t end)
{
    MP4D_stream_t *st = c->st;
    size_t pos = start;
    uint64_t cursor = 0;
    int cursor_valid = 0;
    while (pos + 8 <= end)
    {
        uint32_t type;
        uint64_t bsize;
        int hlen = box_header_in_buf(p + pos, end - pos, &type, &bsize);
        if (hlen <= 0 || bsize > end - pos)
            return ST_FAIL;
        if (type == ST_BOX_TFHD)
        {
            const unsigned char *q = p + pos + hlen;
            size_t left = (size_t)bsize - hlen;
            uint32_t tflags, track_id;
            int idx;
            if (c->have_tfhd || left < 8)
                return ST_FAIL;
            if ((rd_be32(q) >> 24) != 0)
                return ST_FAIL;
            tflags = rd_be32(q) & 0xFFFFFFu;
            if (tflags & ~TFHD_KNOWN_FLAGS)
                return ST_FAIL;
            if (tflags & TFHD_DURATION_IS_EMPTY)
                return ST_FAIL;
            track_id = rd_be32(q + 4);
            idx = find_track_idx(st, track_id);
            if (idx < 0)
                return ST_FAIL;               /* unknown track id */
            c->traf_track_idx = (uint32_t)idx;
            q += 8;
            left -= 8;
            if (tflags & TFHD_BASE_DATA_OFFSET_PRESENT)
            {
                if (left < 8)
                    return ST_FAIL;
                c->base = rd_be64(q);
                q += 8;
                left -= 8;
            }
            if (tflags & TFHD_SAMPLE_DESCRIPTION_INDEX_PRESENT)
            {
                if (left < 4 || rd_be32(q) != 1)
                    return ST_FAIL;
                q += 4;
                left -= 4;
            }
            if (tflags & TFHD_DEFAULT_SAMPLE_DURATION_PRESENT)
            {
                if (left < 4)
                    return ST_FAIL;
                c->tf_default_duration = rd_be32(q);
                c->tf_has_default_duration = 1;
                q += 4;
                left -= 4;
            }
            if (tflags & TFHD_DEFAULT_SAMPLE_SIZE_PRESENT)
            {
                if (left < 4)
                    return ST_FAIL;
                c->tf_default_size = rd_be32(q);
                c->tf_has_default_size = 1;
                q += 4;
                left -= 4;
            }
            if (tflags & TFHD_DEFAULT_SAMPLE_FLAGS_PRESENT)
            {
                if (left < 4)
                    return ST_FAIL;
                c->tf_default_flags = rd_be32(q);
                c->tf_has_default_flags = 1;
                q += 4;
                left -= 4;
            }
            if (tflags & TFHD_DEFAULT_BASE_IS_MOOF)
            {
                if (tflags & TFHD_BASE_DATA_OFFSET_PRESENT)
                    return ST_FAIL;
                c->base = st->moof_start;
            }
            if (!(tflags & (TFHD_BASE_DATA_OFFSET_PRESENT |
                            TFHD_DEFAULT_BASE_IS_MOOF)))
            {
                /* implicit tfhd base data offset is not supported */
                return ST_FAIL;
            }
            c->have_tfhd = 1;
        } else if (type == ST_BOX_TFDT)
        {
            const unsigned char *q = p + pos + hlen;
            size_t left = (size_t)bsize - hlen;
            uint32_t version;
            if (c->have_tfdt || left < 8)
                return ST_FAIL;
            version = rd_be32(q) >> 24;
            if (version == 0)
            {
                if (left < 8)
                    return ST_FAIL;
                c->tfdt = rd_be32(q + 4);
            } else if (version == 1)
            {
                if (left < 12)
                    return ST_FAIL;
                c->tfdt = rd_be64(q + 4);
            } else
                return ST_FAIL;
            c->have_tfdt = 1;
        } else if (type == ST_BOX_TRUN)
        {
            if (!c->have_tfhd)
                return ST_FAIL;
            if (parse_trun(c, p + pos, (size_t)bsize, hlen,
                           &cursor, &cursor_valid) != ST_OK)
                return ST_FAIL;
        } else if (type == ST_BOX_TRAF)
        {
            return ST_FAIL;               /* nested traf: bad parent boundary */
        } else
        {
            /* traf children are restricted to tfhd/tfdt/trun; encryption
               boxes (senc/saiz/saio/...) and anything unsupported fail */
            return ST_FAIL;
        }
        pos += (size_t)bsize;
    }
    return pos == end ? ST_OK : ST_FAIL;
}

static int frags_reserve(MP4D_stream_t *st)
{
    uint32_t ncap;
    st_frag_t *p;
    if (st->frag_count < st->frag_cap)
        return ST_OK;
    ncap = st->frag_cap ? st->frag_cap * 2 : 4;
    if (ncap < 4)
        ncap = 4;
    if ((size_t)ncap * sizeof(st_frag_t) > st->limit)
        return ST_FAIL;
    p = (st_frag_t *)realloc(st->frags, (size_t)ncap * sizeof(st_frag_t));
    if (!p)
        return ST_FAIL;
    st->frags = p;
    st->frag_cap = ncap;
    return ST_OK;
}

static int parse_moof_children(moof_ctx_t *c, const unsigned char *p,
                               size_t start, size_t end, int depth)
{
    MP4D_stream_t *st = c->st;
    size_t pos = start;
    if (depth > ST_MAX_DEPTH)
        return ST_FAIL;
    while (pos + 8 <= end)
    {
        uint32_t type;
        uint64_t bsize;
        int hlen = box_header_in_buf(p + pos, end - pos, &type, &bsize);
        if (hlen <= 0 || bsize > end - pos)
            return ST_FAIL;
        if (type == ST_BOX_MFHD)
        {
            if (bsize < 12 || (rd_be32(p + pos + hlen) >> 24) != 0)
                return ST_FAIL;
        } else if (type == ST_BOX_TRAF)
        {
            st_frag_t *f;
            moof_ctx_t child = *c;
            child.have_tfhd = 0;
            child.have_tfdt = 0;
            child.tf_has_default_duration = 0;
            child.tf_has_default_size = 0;
            child.tf_has_default_flags = 0;
            child.tfdt = 0;
            child.traf_run_first = st->run_count;
            child.traf_run_count = 0;
            if (parse_traf_children(&child, p, pos + hlen,
                                    pos + (size_t)bsize) != ST_OK)
                return ST_FAIL;
            if (!child.have_tfhd || child.traf_run_count == 0)
                return ST_FAIL;
            if (frags_reserve(st) != ST_OK)
                return ST_FAIL;
            f = &st->frags[st->frag_count++];
            f->track_idx = child.traf_track_idx;
            f->has_tfdt = child.have_tfdt;
            f->tfdt = child.tfdt;
            f->run_first = child.traf_run_first;
            f->run_count = child.traf_run_count;
        } else if (type == ST_BOX_MOOF)
        {
            return ST_FAIL;               /* nested moof */
        } else
        {
            /* moof children are restricted to mfhd/traf: encryption boxes
               (senc/saiz/saio/...) and anything unsupported are rejected */
            return ST_FAIL;
        }
        pos += (size_t)bsize;
    }
    return pos == end ? ST_OK : ST_FAIL;
}

static int validate_and_finalize_moof(MP4D_stream_t *st)
{
    moof_ctx_t c;
    uint32_t i, j;
    size_t table_bytes;

    if (st->moofbuf.used > st->limit)
        return ST_FAIL;

    memset(&c, 0, sizeof(c));
    c.st = st;
    st->run_count = 0;
    st->frag_count = 0;

    if (parse_moof_children(&c, st->moofbuf.data, 8, st->moofbuf.used, 0) != ST_OK)
        return ST_FAIL;
    if (st->frag_count == 0 || st->run_count == 0)
        return ST_FAIL;

    /* at most one traf per track per fragment */
    for (i = 0; i < st->frag_count; i++)
        for (j = i + 1; j < st->frag_count; j++)
            if (st->frags[i].track_idx == st->frags[j].track_idx)
                return ST_FAIL;

    /* total storage of the moof description is independently bounded */
    table_bytes = (size_t)st->run_count * sizeof(st_run_t) +
                  (size_t)st->frag_count * sizeof(st_frag_t) +
                  (size_t)st->run_count * sizeof(uint32_t);
    if (table_bytes > st->limit || st->moofbuf.used > st->limit - table_bytes)
        return ST_FAIL;

    /* timeline resolution; tfdt may jump forward but never backwards */
    for (i = 0; i < st->frag_count; i++)
    {
        st_frag_t *f = &st->frags[i];
        st_track_t *tr = &st->tracks[f->track_idx];
        uint64_t base_dts;
        if (f->has_tfdt)
        {
            if (f->tfdt < tr->next_dts)
                return ST_FAIL;
            base_dts = f->tfdt;
        } else
        {
            base_dts = tr->next_dts;      /* first fragment starts at zero */
        }
        for (j = 0; j < f->run_count; j++)
        {
            st_run_t *r = &st->runs[f->run_first + j];
            if (j == 0)
            {
                r->dts = base_dts;
            } else
            {
                st_run_t *prev = &st->runs[f->run_first + j - 1];
                if (prev->dts > UINT64_MAX - prev->duration)
                    return ST_FAIL;
                r->dts = prev->dts + prev->duration;
            }
            /* PTS = DTS + ctts must fit int64_t; negative PTS is allowed. */
            if (r->ctts >= 0)
            {
                if ((uint64_t)r->ctts > (uint64_t)INT64_MAX - r->dts)
                    return ST_FAIL;
            } else if (r->dts > (uint64_t)INT64_MAX)
            {
                uint64_t mag = (uint64_t)(-r->ctts);
                if (mag < r->dts - (uint64_t)INT64_MAX)
                    return ST_FAIL;
            }
        }
    }

    /* delivery order follows addresses, not traf declaration order */
    {
        uint32_t *ord;
        st->order = (uint32_t *)realloc(st->order,
                                        (size_t)st->run_count * sizeof(uint32_t));
        if (!st->order)
            return ST_FAIL;
        ord = st->order;
        for (i = 0; i < st->run_count; i++)
            ord[i] = i;
        for (i = 1; i < st->run_count; i++)      /* insertion sort */
        {
            uint32_t key = ord[i];
            uint64_t ks = st->runs[key].start;
            j = i;
            while (j > 0 && st->runs[ord[j - 1]].start > ks)
            {
                ord[j] = ord[j - 1];
                j--;
            }
            ord[j] = key;
        }
    }
    for (i = 1; i < st->run_count; i++)
    {
        st_run_t *prev = &st->runs[st->order[i - 1]];
        st_run_t *cur = &st->runs[st->order[i]];
        if (cur->start < prev->start + prev->size)
            return ST_FAIL;                   /* overlapping samples */
    }

    return ST_OK;
}

/* mdat bounds are known only when its header arrives; check before delivery */
static int check_mdat_bounds(MP4D_stream_t *st)
{
    uint32_t i;
    for (i = 0; i < st->run_count; i++)
    {
        st_run_t *r = &st->runs[i];
        if (r->start < st->mdat_payload_start ||
            r->start + r->size > st->mdat_payload_end ||
            r->size > st->limit)
            return ST_FAIL;
    }
    return ST_OK;
}

/* ---------------------------------------------------------------------- */
/* sample delivery                                                        */
/* ---------------------------------------------------------------------- */

static int deliver_sample(MP4D_stream_t *st, const st_run_t *r,
                          const unsigned char *payload)
{
    MP4D_stream_sample_t s;
    st_track_t *tr = &st->tracks[r->track_idx];
    s.track_id = tr->track_id;
    s.timescale = tr->timescale;
    s.dts = r->dts;
    s.pts = (int64_t)r->dts + r->ctts;
    s.duration = r->duration;
    s.size = r->size;
    s.flags = r->flags;
    if (st->cb(&s, payload, st->token) != 0)
        return ST_FAIL;
    return ST_OK;
}

/* Consume mdat bytes from the front of the input FIFO, dispatching samples
   in address order. Returns ST_OK while healthy. */
static int pump_mdat(MP4D_stream_t *st)
{
    for (;;)
    {
        st_run_t *r;
        size_t pos_in_buf, avail;

        if (st->mdat_tail)
        {
            /* drain payload bytes after the final sample (gap or padding) */
            size_t take = st->mdat_tail > st->buf.used ?
                          st->buf.used : (size_t)st->mdat_tail;
            st_buf_consume(&st->buf, take);
            st->stream_pos += take;
            st->cursor += take;
            st->mdat_tail -= take;
            if (st->mdat_tail)
                return ST_OK;
        }

        if (st->cur_run >= st->run_count)
        {
            uint32_t i;
            for (i = 0; i < st->frag_count; i++)
            {
                st_frag_t *f = &st->frags[i];
                st_track_t *tr = &st->tracks[f->track_idx];
                st_run_t *last = &st->runs[f->run_first + f->run_count - 1];
                if (last->dts > UINT64_MAX - last->duration)
                    return st_fail(st);          /* DTS must fit uint64_t */
                tr->next_dts = last->dts + last->duration;
            }
            st->have_moof = 0;
            st->have_mdat = 0;
            st->run_count = 0;
            st->frag_count = 0;
            st->cur_run = 0;
            st->moofbuf.used = 0;
            st->sample.used = 0;
            return ST_OK;
        }

        r = &st->runs[st->order[st->cur_run]];

        if (st->cursor < r->start)
        {
            uint64_t gap = r->start - st->cursor;
            size_t take = gap > st->buf.used ? st->buf.used : (size_t)gap;
            if (take == 0)
                return ST_OK;
            st_buf_consume(&st->buf, take);
            st->cursor += take;
            st->stream_pos += take;
            continue;
        }

        /* cursor == r->start: gather r->size bytes */
        pos_in_buf = (size_t)(st->cursor - st->stream_pos);
        if (pos_in_buf >= st->buf.used)
            return ST_OK;                      /* need more bytes */
        avail = st->buf.used - pos_in_buf;

        if (st->sample.used == 0 && avail >= r->size)
        {
            /* whole sample present: hand out the borrowed pointer directly */
            if (deliver_sample(st, r, st->buf.data + pos_in_buf) != ST_OK)
                return st_fail(st);
            st_buf_consume(&st->buf, pos_in_buf + r->size);
            st->cursor += r->size;
            st->stream_pos = st->cursor;
            st->cur_run++;
        } else
        {
            /* sample split across feeds: reassemble in the one-sample buffer */
            size_t need = r->size - st->sample.used;
            size_t take = avail < need ? avail : need;
            if (st_buf_reserve(&st->sample, st->sample.used + take,
                               st->limit) != ST_OK)
                return st_fail(st);
            memcpy(st->sample.data + st->sample.used,
                   st->buf.data + pos_in_buf, take);
            st->sample.used += (uint32_t)take;
            st_buf_consume(&st->buf, pos_in_buf + take);
            st->cursor += take;
            st->stream_pos = st->cursor;
            if (st->sample.used >= r->size)
            {
                if (st->sample.used != r->size)
                    return st_fail(st);
                if (deliver_sample(st, r, st->sample.data) != ST_OK)
                    return st_fail(st);
                st->sample.used = 0;
                st->cur_run++;
            } else
            {
                return ST_OK;                  /* wait for the remainder */
            }
        }
    }
}

/* ---------------------------------------------------------------------- */
/* top level push parsing                                                 */
/* ---------------------------------------------------------------------- */

static int pump(MP4D_stream_t *st)
{
    for (;;)
    {
        uint32_t type;
        uint64_t bsize;
        int hlen;

        if (st->state == ST_STATE_FAILED)
            return ST_FAIL;

        if (st->skip_remaining)
        {
            size_t take = st->skip_remaining > st->buf.used ?
                          st->buf.used : (size_t)st->skip_remaining;
            st_buf_consume(&st->buf, take);
            st->skip_remaining -= take;
            st->stream_pos += take;
            if (st->skip_remaining)
                return ST_OK;
        }

        if (st->state == ST_STATE_INIT)
        {
            /* init boxes are accumulated whole, each bounded by the limit */
            if (st->buf.used)
            {
                if (st_buf_append(&st->initbuf, st->buf.data, st->buf.used,
                                  st->limit) != ST_OK)
                    return st_fail(st);
                st->stream_pos += st->buf.used;
                st->buf.used = 0;
            }
            if (process_init(st) != ST_OK)
                return st_fail(st);
            if (st->state == ST_STATE_INIT)
                return ST_OK;
            /* moov published: media bytes may already be in the FIFO */
        }

        if (st->state != ST_STATE_MEDIA)
            return ST_OK;

        if (st->have_mdat)
        {
            if (pump_mdat(st) != ST_OK)
                return ST_FAIL;
            if (st->have_mdat)
                return ST_OK;
            continue;
        }

        if (st->have_moof)
        {
            /* the box immediately following a moof must be its mdat */
            hlen = box_header_in_buf(st->buf.data, st->buf.used, &type, &bsize);
            if (hlen == 0)
                return ST_OK;
            if (hlen < 0 || type != ST_BOX_MDAT || bsize < (uint64_t)hlen)
                return st_fail(st);
            st->mdat_payload_start = st->stream_pos + hlen;
            if (bsize - hlen > UINT64_MAX - st->mdat_payload_start)
                return st_fail(st);
            st->mdat_payload_end = st->mdat_payload_start + (bsize - hlen);
            if (check_mdat_bounds(st) != ST_OK)
                return st_fail(st);
            st->have_mdat = 1;
            st->mdat_tail = 0;
            st_buf_consume(&st->buf, hlen);
            st->stream_pos += hlen;
            st->cursor = st->stream_pos;
            st->cur_run = 0;
            st->sample.used = 0;
            /* any payload bytes beyond the last addressed sample */
            {
                st_run_t *last = &st->runs[st->order[st->run_count - 1]];
                uint64_t last_end = last->start + last->size;
                if (last_end > st->mdat_payload_end)
                    return st_fail(st);
                st->mdat_tail = st->mdat_payload_end - last_end;
            }
            continue;
        }

        if (st->moof_need)
        {
            /* continue collecting a moof that spanned feeds */
            size_t take = st->moof_need > st->buf.used ?
                          st->buf.used : (size_t)st->moof_need;
            if (st_buf_append(&st->moofbuf, st->buf.data, take,
                              st->limit) != ST_OK)
                return st_fail(st);
            st_buf_consume(&st->buf, take);
            st->stream_pos += take;
            st->moof_need -= take;
            if (st->moof_need)
                return ST_OK;
            if (validate_and_finalize_moof(st) != ST_OK)
                return st_fail(st);
            st->have_moof = 1;
            continue;
        }

        /* need a new top-level box */
        hlen = box_header_in_buf(st->buf.data, st->buf.used, &type, &bsize);
        if (hlen == 0)
            return ST_OK;
        if (hlen < 0)
            return st_fail(st);
        if (bsize > SIZE_MAX)
            return st_fail(st);

        if (type != ST_BOX_MOOF && type != ST_BOX_MDAT)
        {
            /* unknown/non-media top-level box: stream over it */
            st->skip_remaining = bsize;
            continue;
        }
        if (type == ST_BOX_MDAT)
            return st_fail(st);               /* mdat without a moof */

        st->moof_start = st->stream_pos;
        st->moofbuf.used = 0;
        st->moof_need = bsize;
    }
}

MP4D_stream_t *MP4D_stream_open(size_t limit, MP4D_stream_cb cb, void *token)
{
    MP4D_stream_t *st;
    if (limit == 0 || !cb)
        return NULL;
    st = (MP4D_stream_t *)calloc(1, sizeof(MP4D_stream_t));
    if (!st)
        return NULL;
    st->cb = cb;
    st->token = token;
    st->limit = limit;
    st->state = ST_STATE_INIT;
    return st;
}

int MP4D_stream_feed(MP4D_stream_t *st, const void *data, size_t bytes)
{
    const unsigned char *p = (const unsigned char *)data;
    if (!st)
        return bytes == 0 ? ST_OK : ST_FAIL;
    if (st->state == ST_STATE_FAILED)
        return ST_FAIL;
    if (bytes == 0)
        return ST_OK;                       /* feed(NULL,0) on a healthy stream */
    if (!p)
        return st_fail(st);                 /* non-empty feed needs real data */
    if (st->state == ST_STATE_FINISHED)
        return st_fail(st);
    /* Stream an arbitrarily large chunk through the bounded FIFO: fill it,
       pump, and repeat. A single retained object that cannot make progress
       once the FIFO is full is genuinely over the limit and must fail. */
    while (bytes)
    {
        size_t fit, take;
        if (st->buf.used >= st->limit)
        {
            if (pump(st) != ST_OK || st->buf.used >= st->limit)
                return st_fail(st);
        }
        fit = st->limit - st->buf.used;
        take = bytes < fit ? bytes : fit;
        if (st_buf_reserve(&st->buf, st->buf.used + take, st->limit) != ST_OK)
            return st_fail(st);
        memcpy(st->buf.data + st->buf.used, p, take);
        st->buf.used += take;
        p += take;
        bytes -= take;
        if (pump(st) != ST_OK)
            return ST_FAIL;
    }
    return ST_OK;
}

int MP4D_stream_finish(MP4D_stream_t *st)
{
    if (!st)
        return ST_FAIL;
    if (st->state == ST_STATE_FINISHED)
        return ST_OK;                       /* idempotent */
    if (st->state == ST_STATE_FAILED)
        return ST_FAIL;
    /* Retained bytes or an unfinished init/moof/sample/mdat all fail; samples
       already delivered are not rolled back. */
    if (st->buf.used != 0 || st->initbuf.used != 0 || st->moofbuf.used != 0 ||
        st->sample.used != 0 || st->skip_remaining != 0 || st->moof_need != 0 ||
        st->state != ST_STATE_MEDIA || st->have_moof || st->have_mdat)
        return st_fail(st);
    st->state = ST_STATE_FINISHED;
    return ST_OK;
}

void MP4D_stream_close(MP4D_stream_t *st)
{
    if (!st)
        return;
    MP4D_close(&st->d);
    free(st->tracks);
    free(st->runs);
    free(st->frags);
    free(st->order);
    free(st->buf.data);
    free(st->initbuf.data);
    free(st->moofbuf.data);
    free(st->sample.data);
    free(st);
}
