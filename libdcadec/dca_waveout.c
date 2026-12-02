/*
 * This file is part of libdcadec.
 *
 * This library is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Lesser General Public License as published by the
 * Free Software Foundation; either version 2.1 of the License, or (at your
 * option) any later version.
 *
 * This library is distributed in the hope that it will be useful, but WITHOUT
 * ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
 * FITNESS FOR A PARTICULAR PURPOSE. See the GNU Lesser General Public License
 * for more details.
 *
 * You should have received a copy of the GNU Lesser General Public License
 * along with this library; if not, write to the Free Software Foundation,
 * Inc., 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA
 */

#include "common.h"
#include "dca_waveout.h"

#ifdef _WIN32
#include <windows.h>
#include <fcntl.h>
#include <io.h>
#else
#include <unistd.h>
#endif

enum waveout_mode {
    WAVEOUT_MULTI,  ///< One interleaved multi-channel WAV file
    WAVEOUT_MONO,   ///< One mono WAV file per native DTS channel
    WAVEOUT_PLAN    ///< Outputs described by a splitting plan
};

struct waveout_track {
    FILE        *fp;                ///< Output file
    char        *name;              ///< Output file name
    uint64_t    size;               ///< Size of PCM data written
    int         channel_mask;       ///< Target WAVEFORMATEXTENSIBLE channel mask
    int         nchannels;          ///< Number of interleaved slots
    int         block_align;        ///< Alignment of PCM data block
    int         speakers[DCADEC_SPKR_COUNT]; ///< Native speaker bit per slot
};

struct dcadec_waveout {
    FILE        *fp[SPEAKER_COUNT]; ///< Output file(s) for legacy modes
    uint64_t    size;       ///< Size of PCM data written (legacy modes)
    uint8_t     *buffer;    ///< PCM data conversion buffer
    char        *pattern;   ///< Filename pattern for writing multiple mono files
    int         flags;      ///< Option flags passed to dcadec_waveout_open()

    int         channel_mask;       ///< WAVEFORMATEXTENSIBLE channel mask
    int         nchannels;          ///< Number of channels
    int         sample_rate;        ///< Audio sample rate
    int         bits_per_sample;    ///< Audio PCM resolution
    int         bytes_per_sample;   ///< Number of bytes per sample
    int         block_align;        ///< Alignment of PCM data block

    enum waveout_mode mode;         ///< Active output mode
    bool        started;            ///< First batch was written successfully
    int         failed_track;       ///< First track that failed on disk, or -1
    int         ntracks;            ///< Number of planned outputs
    struct waveout_track *tracks;   ///< Planned outputs
};

static const char * const dca_speaker_names[] = {
    "C",    "L",    "R",    "Ls",
    "Rs",   "LFE",  "Cs",   "Lsr",
    "Rsr",  "Lss",  "Rss",  "Lc",
    "Rc",   "Lh",   "Ch",   "Rh",
    "LFE2", "Lw",   "Rw",   "Oh",
    "Lhs",  "Rhs",  "Chr",  "Lhr",
    "Rhr",  "Cl",   "Ll",   "Rl",
    "RSV1", "RSV2", "RSV3", "RSV4"
};

struct header_buf {
    uint8_t data[68];
    size_t  size;
};

static void write_u16(struct header_buf *buf, int v)
{
    assert(buf->size <= sizeof(buf->data) - 2);
    buf->data[buf->size + 0] = (v >> 0) & 0xff;
    buf->data[buf->size + 1] = (v >> 8) & 0xff;
    buf->size += 2;
}

static void write_u32(struct header_buf *buf, int v)
{
    assert(buf->size <= sizeof(buf->data) - 4);
    buf->data[buf->size + 0] = (v >>  0) & 0xff;
    buf->data[buf->size + 1] = (v >>  8) & 0xff;
    buf->data[buf->size + 2] = (v >> 16) & 0xff;
    buf->data[buf->size + 3] = (v >> 24) & 0xff;
    buf->size += 4;
}

static int write_header(struct dcadec_waveout *wave, FILE *fp,
                        int channel_mask, int nchannels, int block_align,
                        uint64_t size)
{
    bool extensible = !(wave->flags & DCADEC_WAVEOUT_FLAG_MONO);

    struct header_buf buf;
    buf.size = 0;

    write_u32(&buf, TAG_RIFF);
    if (size && size <= UINT32_MAX - (36 + 24 * extensible))
        write_u32(&buf, (uint32_t)(size + 36 + 24 * extensible));
    else
        write_u32(&buf, 0);

    write_u32(&buf, TAG_WAVE);

    write_u32(&buf, TAG_fmt);
    write_u32(&buf, 16 + 24 * extensible);

    // wFormatTag
    write_u16(&buf, extensible ? 0xfffe : 0x0001);

    // nChannels
    write_u16(&buf, extensible ? nchannels : 1);

    // nSamplesPerSec
    write_u32(&buf, wave->sample_rate);

    // nAvgBytesPerSec
    write_u32(&buf, wave->sample_rate * block_align);

    // nBlockAlign
    write_u16(&buf, block_align);

    // wBitsPerSample
    write_u16(&buf, wave->bytes_per_sample << 3);

    if (extensible) {
        // cbSize
        write_u16(&buf, 22);

        // wValidBitsPerSample
        write_u16(&buf, wave->bits_per_sample);

        // dwChannelMask
        write_u32(&buf, channel_mask);

        // SubFormat
        write_u32(&buf, 1);
        write_u32(&buf, 0x00100000);
        write_u32(&buf, 0xaa000080);
        write_u32(&buf, 0x719b3800);
    }

    write_u32(&buf, TAG_data);
    if (size <= UINT32_MAX)
        write_u32(&buf, (uint32_t)size);
    else
        write_u32(&buf, 0);

    if (fwrite(buf.data, buf.size, 1, fp) != 1)
        return -DCADEC_EIO;

    return 0;
}

static int write_data(struct dcadec_waveout *wave, FILE *fp,
                      int **samples, int nsamples, int nchannels)
{
    int limit = 1 << (wave->bits_per_sample - 1);
    int mask = ~((1 << wave->bits_per_sample) - 1);
    int bps = wave->bytes_per_sample;
    int nclipped = 0;

    uint8_t *dst = wave->buffer;
    for (int i = 0; i < nsamples; i++) {
        for (int j = 0; j < nchannels; j++) {
            int sample = samples[j][i];

            if ((sample + limit) & mask) {
                sample = (sample >> 31) ^ (limit - 1);
                nclipped++;
            }

            switch (bps) {
            case 4:
                dst[0] = (sample >>  0) & 0xff;
                dst[1] = (sample >>  8) & 0xff;
                dst[2] = (sample >> 16) & 0xff;
                dst[3] = (sample >> 24) & 0xff;
                break;
            case 3:
                dst[0] = (sample >>  0) & 0xff;
                dst[1] = (sample >>  8) & 0xff;
                dst[2] = (sample >> 16) & 0xff;
                break;
            case 2:
                dst[0] = (sample >>  0) & 0xff;
                dst[1] = (sample >>  8) & 0xff;
                break;
            case 1:
                dst[0] = (sample >>  0) & 0xff;
                break;
            default:
                return -DCADEC_EINVAL;
            }

            dst += bps;
        }
    }

    if (nclipped && !(wave->flags & DCADEC_WAVEOUT_FLAG_CLIP))
        return -DCADEC_EOVERFLOW;

    if (fwrite(wave->buffer, wave->block_align, nsamples, fp) != (size_t)nsamples)
        return -DCADEC_EIO;

    return nclipped;
}

/**
 * Check the whole planned request against the incoming native source mask and
 * derive the source plane index of every native speaker. Returns 0 when the
 * request is valid, negative error code otherwise. Never touches output
 * state, so a failure leaves every opened track unchanged.
 */
static int plan_validate(struct dcadec_waveout *wave, int channel_mask,
                         int sample_rate, int bits_per_sample,
                         int src_index[DCADEC_SPKR_COUNT])
{
    // All 32 bits are defined native speaker positions; the mask is kept in
    // a signed int so the high bit must not be treated as a sign error.
    if (!channel_mask)
        return -DCADEC_EINVAL;
    if (wave->started) {
        if (sample_rate != wave->sample_rate || bits_per_sample != wave->bits_per_sample)
            return -DCADEC_EOUTCHG;
    }

    // Plane order is derived from the native mask passed in with this batch.
    for (int i = 0, j = 0; i < DCADEC_SPKR_COUNT; i++) {
        if (channel_mask & (1u << i))
            src_index[i] = j++;
        else
            src_index[i] = -1;
    }

    // Every track must have all of its source speakers present in this batch.
    for (int t = 0; t < wave->ntracks; t++) {
        struct waveout_track *tr = &wave->tracks[t];
        for (int k = 0; k < tr->nchannels; k++) {
            if (!((uint32_t)channel_mask & (uint32_t)tr->speakers[k]))
                return -DCADEC_EINVAL;
        }
    }

    return 0;
}

/**
 * Range-check every sample of every planned slot before any file is touched.
 * Out-of-range samples fail the whole batch unless clipping was requested,
 * so an overflow never leaves earlier tracks with frames that later tracks
 * lack. Returns the total number of samples that will be clipped.
 */
static int plan_check_range(struct dcadec_waveout *wave, int **samples,
                            int nsamples,
                            const int src_index[DCADEC_SPKR_COUNT])
{
    int limit = 1 << (wave->bits_per_sample - 1);
    int mask = ~((1 << wave->bits_per_sample) - 1);
    int nclipped = 0;

    for (int t = 0; t < wave->ntracks; t++) {
        struct waveout_track *tr = &wave->tracks[t];
        for (int k = 0; k < tr->nchannels; k++) {
            int index = dca_clz((uint32_t)tr->speakers[k]) ^ 31;
            int *plane = samples[src_index[index]];
            for (int i = 0; i < nsamples; i++) {
                if ((plane[i] + limit) & mask) {
                    if (!(wave->flags & DCADEC_WAVEOUT_FLAG_CLIP))
                        return -DCADEC_EOVERFLOW;
                    nclipped++;
                }
            }
        }
    }

    return nclipped;
}

/**
 * Open all planned output files and write their headers. Called only after the
 * whole first batch has been validated. On failure marks the offending track
 * and stops the session; files of earlier tracks may already exist, but no
 * PCM frame has been written to any track.
 */
static int plan_start(struct dcadec_waveout *wave)
{
    for (int t = 0; t < wave->ntracks; t++) {
        struct waveout_track *tr = &wave->tracks[t];

        if (!(tr->fp = fopen(tr->name, "wb"))) {
            wave->failed_track = t;
            return -DCADEC_EIO;
        }

        int ret = write_header(wave, tr->fp, tr->channel_mask, tr->nchannels,
                               tr->block_align, tr->size);
        if (ret < 0) {
            wave->failed_track = t;
            return ret;
        }
    }

    wave->started = true;
    return 0;
}

static int waveout_write_plan(struct dcadec_waveout *wave, int **samples,
                              int nsamples, int channel_mask,
                              int sample_rate, int bits_per_sample)
{
    if (wave->failed_track >= 0)
        return -DCADEC_EIO;

    int src_index[DCADEC_SPKR_COUNT];
    int ret = plan_validate(wave, channel_mask, sample_rate, bits_per_sample,
                            src_index);
    if (ret < 0)
        return ret;

    if (!wave->started) {
        wave->channel_mask = channel_mask;
        wave->nchannels = dca_popcount(channel_mask);
        wave->sample_rate = sample_rate;
        wave->bits_per_sample = bits_per_sample;
        wave->bytes_per_sample = (bits_per_sample + 7) >> 3;
        for (int t = 0; t < wave->ntracks; t++)
            wave->tracks[t].block_align =
                wave->tracks[t].nchannels * wave->bytes_per_sample;
    }

    // Validate all samples before touching any file, so an overflow cannot
    // leave earlier tracks with frames that later tracks lack.
    int nclipped = plan_check_range(wave, samples, nsamples, src_index);
    if (nclipped < 0)
        return nclipped;

    if (!wave->started) {
        ret = plan_start(wave);
        if (ret < 0)
            return ret;
    }

    // Conversion buffer must fit the widest of the planned outputs.
    int max_block_align = 0;
    for (int t = 0; t < wave->ntracks; t++)
        max_block_align = DCA_MAX(max_block_align, wave->tracks[t].block_align);
    if (ta_alloc_fast(wave, &wave->buffer, nsamples, max_block_align) < 0)
        return -DCADEC_ENOMEM;

    for (int t = 0; t < wave->ntracks; t++) {
        struct waveout_track *tr = &wave->tracks[t];
        int *slots[DCADEC_SPKR_COUNT];

        for (int k = 0; k < tr->nchannels; k++) {
            int index = dca_clz((uint32_t)tr->speakers[k]) ^ 31;
            slots[k] = samples[src_index[index]];
        }

        // write_data() sizes its writes through wave->block_align.
        wave->block_align = tr->block_align;
        ret = write_data(wave, tr->fp, slots, nsamples, tr->nchannels);
        if (ret < 0) {
            // A disk write failed while persisting this track. Stop the
            // session and report the failed track; earlier tracks of this
            // batch may already hold the new frames, so the batch is not
            // reported as success and the session should be discarded.
            wave->failed_track = t;
            return ret;
        }
        tr->size += nsamples * tr->block_align;
    }

    return nclipped;
}

DCADEC_API int dcadec_waveout_write(struct dcadec_waveout *wave, int **samples,
                                    int nsamples, int channel_mask,
                                    int sample_rate, int bits_per_sample)
{
    int ret, nclipped;

    if (nsamples == 0)
        return 0;
    if (nsamples < 0)
        return -DCADEC_EINVAL;
    if (!wave)
        return -DCADEC_EINVAL;
    if (!samples)
        return -DCADEC_EINVAL;
    if (!channel_mask)
        return -DCADEC_EINVAL;
    if (sample_rate < 8000 || sample_rate > 384000)
        return -DCADEC_EINVAL;
    if (bits_per_sample < 8 || bits_per_sample > 32)
        return -DCADEC_EINVAL;

    if (wave->mode == WAVEOUT_PLAN)
        return waveout_write_plan(wave, samples, nsamples, channel_mask,
                                  sample_rate, bits_per_sample);

    if (!wave->size) {
        wave->channel_mask = channel_mask;
        wave->nchannels = dca_popcount(channel_mask);
        wave->sample_rate = sample_rate;
        wave->bits_per_sample = bits_per_sample;
        wave->bytes_per_sample = (bits_per_sample + 7) >> 3;

        if (wave->flags & DCADEC_WAVEOUT_FLAG_MONO) {
            wave->block_align = wave->bytes_per_sample;
            for (int i = 0, j = 0; i < SPEAKER_COUNT; i++) {
                if (!(wave->channel_mask & (1U << i)))
                    continue;

                if (!wave->fp[j]) {
                    char name[1024];
                    sprintf(name, wave->pattern, dca_speaker_names[i]);
                    if (!(wave->fp[j] = fopen(name, "wb")))
                        return -DCADEC_EIO;
                }

                if ((ret = write_header(wave, wave->fp[j], wave->channel_mask,
                                        1, wave->block_align, wave->size)) < 0)
                    return ret;

                j++;
            }
        } else {
            wave->block_align = wave->nchannels * wave->bytes_per_sample;
            if ((ret = write_header(wave, wave->fp[0], wave->channel_mask,
                                    wave->nchannels, wave->block_align,
                                    wave->size)) < 0)
                return ret;
        }
    } else {
        if (channel_mask != wave->channel_mask)
            return -DCADEC_EOUTCHG;
        if (sample_rate != wave->sample_rate)
            return -DCADEC_EOUTCHG;
        if (bits_per_sample != wave->bits_per_sample)
            return -DCADEC_EOUTCHG;
    }

    if (ta_alloc_fast(wave, &wave->buffer, nsamples, wave->block_align) < 0)
        return -DCADEC_ENOMEM;

    if (wave->flags & DCADEC_WAVEOUT_FLAG_MONO) {
        nclipped = 0;
        for (int i = 0; i < wave->nchannels; i++) {
            if ((ret = write_data(wave, wave->fp[i], &samples[i], nsamples, 1)) < 0)
                return ret;
            nclipped += ret;
        }
    } else {
        if ((ret = write_data(wave, wave->fp[0], samples, nsamples, wave->nchannels)) < 0)
            return ret;
        nclipped = ret;
    }

    wave->size += nsamples * wave->block_align;
    return nclipped;
}

DCADEC_API struct dcadec_waveout *dcadec_waveout_open_plan(
    const struct dcadec_waveout_plan *plan, int ntracks, int flags)
{
    if (!plan || ntracks <= 0 || ntracks > DCADEC_SPKR_COUNT)
        return NULL;

    struct dcadec_waveout *wave = ta_znew(NULL, struct dcadec_waveout);
    if (!wave)
        return NULL;

    wave->mode = WAVEOUT_PLAN;
    wave->failed_track = -1;
    wave->ntracks = ntracks;
    // Plan outputs are always extensible; the mono flag has no meaning here.
    wave->flags = flags & ~DCADEC_WAVEOUT_FLAG_MONO;

    wave->tracks = ta_znew_array(wave, struct waveout_track, ntracks);
    if (!wave->tracks)
        goto fail;

    for (int t = 0; t < ntracks; t++) {
        const struct dcadec_waveout_plan *src = &plan[t];
        struct waveout_track *tr = &wave->tracks[t];

        if (!src->name || !src->speakers || src->nslots <= 0 ||
            src->nslots > DCADEC_SPKR_COUNT || !src->channel_mask)
            goto fail;
        if (dca_popcount(src->channel_mask) != src->nslots)
            goto fail;

        // Output names must be unique so no two tracks share one file.
        for (int u = 0; u < t; u++) {
            if (!strcmp(wave->tracks[u].name, src->name))
                goto fail;
        }

        if (!(tr->name = ta_strdup(wave, src->name)))
            goto fail;

        bool seen[DCADEC_SPKR_COUNT] = { false };
        for (int k = 0; k < src->nslots; k++) {
            // Work unsigned: the highest speaker bit is negative as an int,
            // so signed (speaker - 1) would overflow there.
            uint32_t speaker = (uint32_t)src->speakers[k];

            // Each entry must name exactly one of the 32 native speaker bits.
            if (!speaker || (speaker & (speaker - 1)))
                goto fail;

            int index = dca_clz(speaker) ^ 31;
            if (seen[index])
                goto fail;
            seen[index] = true;
            tr->speakers[k] = (int)speaker;
        }

        tr->channel_mask = src->channel_mask;
        tr->nchannels = src->nslots;
    }

    return wave;

fail:
    ta_free(wave);
    return NULL;
}

DCADEC_API int dcadec_waveout_failed_track(struct dcadec_waveout *wave)
{
    if (!wave || wave->mode != WAVEOUT_PLAN)
        return -1;
    return wave->failed_track;
}

DCADEC_API struct dcadec_waveout *dcadec_waveout_open(const char *name, int flags)
{
    if (flags & DCADEC_WAVEOUT_FLAG_MONO) {
        if (!name || strlen(name) >= 1020)
            return NULL;
        char *p = strchr(name, '%');
        if (!p || p[1] != 's' || strchr(p + 2, '%'))
            return NULL;
    }

    struct dcadec_waveout *wave = ta_znew(NULL, struct dcadec_waveout);
    if (!wave)
        return NULL;

    wave->mode = (flags & DCADEC_WAVEOUT_FLAG_MONO) ? WAVEOUT_MONO
                                                    : WAVEOUT_MULTI;
    wave->failed_track = -1;

    if (name) {
        if (flags & DCADEC_WAVEOUT_FLAG_MONO) {
            if (!(wave->pattern = ta_strdup(wave, name)))
                goto fail;
        } else {
            if (!(wave->fp[0] = fopen(name, "wb")))
                goto fail;
        }
    } else {
        int fd;
#ifdef _WIN32
        if ((fd = _dup(STDOUT_FILENO)) < 0)
            goto fail;
        if (_setmode(fd, _O_BINARY) < 0) {
            _close(fd);
            goto fail;
        }
        if (!(wave->fp[0] = _fdopen(fd, "wb"))) {
            _close(fd);
            goto fail;
        }
#else
        if ((fd = dup(STDOUT_FILENO)) < 0)
            goto fail;
        if (!(wave->fp[0] = fdopen(fd, "wb"))) {
            close(fd);
            goto fail;
        }
#endif
    }

    wave->flags = flags;
    return wave;

fail:
    ta_free(wave);
    return NULL;
}

DCADEC_API void dcadec_waveout_close(struct dcadec_waveout *wave)
{
    if (!wave)
        return;

    if (wave->mode == WAVEOUT_PLAN) {
        for (int t = 0; t < wave->ntracks; t++) {
            struct waveout_track *tr = &wave->tracks[t];
            if (!tr->fp)
                continue;
            if (tr->size && !fseeko(tr->fp, 0, SEEK_SET))
                write_header(wave, tr->fp, tr->channel_mask, tr->nchannels,
                             tr->block_align, tr->size);
            fclose(tr->fp);
        }
        ta_free(wave);
        return;
    }

    for (int i = 0; i < SPEAKER_COUNT; i++) {
        if (wave->fp[i]) {
            bool can_seek = true;
#ifdef _WIN32
            can_seek = GetFileType((HANDLE)_get_osfhandle(_fileno(wave->fp[i]))) == FILE_TYPE_DISK;
#endif
            if (wave->size && can_seek && !fseeko(wave->fp[i], 0, SEEK_SET))
                write_header(wave, wave->fp[i], wave->channel_mask,
                             (wave->flags & DCADEC_WAVEOUT_FLAG_MONO) ? 1
                                                                     : wave->nchannels,
                             wave->block_align, wave->size);
            fclose(wave->fp[i]);
        }
    }

    ta_free(wave);
}
