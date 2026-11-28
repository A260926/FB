// decorr_blocks.c
//
// End-to-end checks that drive hand-built, legal WavPack blocks through the public decoder
// chain (WavpackOpenFileInputEx64 / WavpackUnpackSamples / WavpackSeekSample64).
//
// Each block is generated from an explicit, ordered decorrelation plan: term order, delta,
// recovered weights, recovered (logarithmic) history and the residual values themselves.  The
// entropy bitstream is produced by the library's entropy writer, but the expected PCM and the
// block CRC are computed by the independent natural-time model in decorr_common.h.
//
// The tests cover a multi-level chain whose declared order differs from the decode execution
// order, mono and stereo, several block sizes, full-block versus 1/7/17-frame interleaved
// reads, metadata-based reinitialisation at block boundaries, a public seek followed by a
// re-read, and two decoder instances interleaved frame-by-frame.

#define DREF_HOST
#include "decorr_common.h"

static uint32_t dref_seed_state;

static int dref_rand_residual (void)
{
    dref_seed_state = dref_seed_state * 1664525u + 1013904223u;
    return (int) (dref_seed_state >> 17) % 21 - 10;
}

// The deliberate multi-level chain.  Declaration order 0..5 is 18, 3, -3, 2, -1, 17; the
// decoder therefore executes 17, -1, 2, -3, 3, 18.  The two orders are clearly different.
static const int dref_chain_terms [6] = { 18, 3, -3, 2, -1, 17 };
static const int dref_chain_delta [6] = { 1, 1, 1, 1, 1, 1 };
static const int dref_chain_weightA [6] = { 192, 161, -192, 129, 160, -128 };
static const int dref_chain_weightB [6] = { -191, 128, 193, -127, -160, 159 };

// Fill one plan from the chain template.  block_index identifies the block; the history and
// residuals are seeded from it so that successive blocks are distinctly different.
static void dref_make_chain_plan (dref_plan *p, int64_t block_index, int frames, int nch,
    uint32_t seed, int weight_count, int sample_count)
{
    int i;

    dref_plan_zero (p);
    p->nch = nch;
    p->bits = (block_index & 1) ? 16 : 24;
    p->frames = frames;
    p->block_index = block_index;
    p->srate_index = (block_index & 1) ? 3 : 10;
    p->nterms = 6;
    p->weight_count = weight_count;
    p->sample_count = sample_count;

    for (i = 0; i < 6; ++i) {
        struct dref_plan_term *t = &p->terms [i];
        int32_t base = (int32_t) (block_index * 5 + i * 137);

        t->delta = dref_chain_delta [i];
        t->weight_A = dref_chain_weightA [i];
        t->weight_B = dref_chain_weightB [i];

        if (nch == 1) {
            // Negative terms are stereo-only; substitute the equivalent positive delay.
            static const int mono_terms [6] = { 18, 3, 4, 2, 5, 17 };
            t->term = mono_terms [i];
        }
        else
            t->term = dref_chain_terms [i];

        if (t->term > MAX_TERM) {
            t->samples_A [0] = base + 700;
            t->samples_A [1] = base - 300;
            t->samples_B [0] = -base + 500;
            t->samples_B [1] = base + 180;
        }
        else if (t->term < 0) {
            t->prev_A = base + 120;
            t->prev_B = -base + 160;
        }
        else {
            int k;

            for (k = 0; k < t->term; ++k) {
                t->samples_A [k] = base + 220 + k * 23;
                t->samples_B [k] = -base - 180 + k * 17;
            }
        }
    }

    dref_seed_state = seed;

    for (i = 0; i < frames; ++i) {
        int j;

        for (j = 0; j < nch; ++j)
            p->residuals [i * nch + j] = dref_rand_residual ();
    }
}

// Build a file of several chain blocks; each block's history is stored so the decoder can
// restart from metadata at every boundary.
static int dref_build_chain_file (dref_file *f, int frames, int nch, int64_t first_index)
{
    int b;

    memset (f, 0, sizeof (*f));

    for (b = 0; b < 3; ++b) {
        dref_plan p;
        int32_t pcm [DREF_MAXFRAMES * DREF_MAXCH];

        dref_make_chain_plan (&p, first_index + (int64_t) b * frames, frames, nch,
            0x5eed0000u + (uint32_t) b * 7919u + (uint32_t) nch, 6,
            nch == 2 ? 6 : 3);
        p.total_samples = first_index + (int64_t) 3 * frames;
        dref_model_pcm (&p, pcm);

        if (!dref_file_add_block (f, &p, pcm)) {
            dref_file_reset (f);
            return 0;
        }
    }

    return dref_file_finish (f);
}

// Drive two decoder instances over the same wire, alternating frame-by-frame and checking both
// against independently-advancing models.
static void dref_run_two_instances (const dref_file *f, uint32_t step)
{
    dref_mem memA, memB;
    WavpackStreamReader64 rA, rB;
    WavpackContext *a, *b;
    dref_model mA, mB;
    char error [80];
    int32_t outA [DREF_MAXFRAMES * DREF_MAXCH], outB [DREF_MAXFRAMES * DREF_MAXCH];
    int64_t total = 0;

    memset (&memA, 0, sizeof (memA));
    memset (&memB, 0, sizeof (memB));
    memset (&mA, 0, sizeof (mA));
    memset (&mB, 0, sizeof (mB));
    memset (error, 0, sizeof (error));
    dref_obs_count = 0;

    memA.data = memB.data = f->wire;
    memA.length = memB.length = f->wire_length;
    dref_reader_init (&rA);
    dref_reader_init (&rB);
    a = WavpackOpenFileInputEx64 (&rA, &memA, NULL, error, 0, 0);
    b = WavpackOpenFileInputEx64 (&rB, &memB, NULL, error, 0, 0);

    if (!a || !b) {
        printf ("DECORR_TWO_INSTANCE_OPEN_FAILED %s\n", error);
        if (a) WavpackCloseFile (a);
        if (b) WavpackCloseFile (b);
        return;
    }

    while (total < f->total_samples) {
        uint32_t chunk = step;
        uint32_t gotA, gotB;
        int mark, i;

        if (chunk > (uint32_t) (f->total_samples - total))
            chunk = (uint32_t) (f->total_samples - total);

        mark = dref_obs_count;
        dref_active_instance = 1;
        gotA = WavpackUnpackSamples (a, outA, chunk);

        for (i = mark; i < dref_obs_count; ++i)
            if (dref_obs [i].instance == 1 && dref_obs [i].stream == 0)
                dref_process_entry (&mA, f, &dref_obs [i], outA, gotA, total, 0);

        mark = dref_obs_count;
        dref_active_instance = 2;
        gotB = WavpackUnpackSamples (b, outB, chunk);

        for (i = mark; i < dref_obs_count; ++i)
            if (dref_obs [i].instance == 2 && dref_obs [i].stream == 0)
                dref_process_entry (&mB, f, &dref_obs [i], outB, gotB, total, 0);

        if (gotA != chunk || gotB != chunk)
            dref_report_failure (0, -1, -1, total, "two-instance-frames", (long) gotA, (long) chunk);

        total += chunk;
    }

    if (WavpackGetNumErrors (a) || WavpackGetNumErrors (b))
        dref_report_failure (0, -1, -1, total, "two-instance-errors",
            WavpackGetNumErrors (a) + WavpackGetNumErrors (b), 0);

    WavpackCloseFile (a);
    WavpackCloseFile (b);
}

// Build a short file with the public encoder for one channel layout, decode it back through
// the public input API, and verify the samples.  This is the compatibility cross-check that
// the planned blocks above are the primary evidence against.
struct dref_capture {
    unsigned char *buf;
    int len, cap;
};

static int dref_capture_block (struct dref_capture *cap, unsigned char *data, int32_t bcount)
{
    if (cap->len + bcount > cap->cap)
        return 0;

    memcpy (cap->buf + cap->len, data, (size_t) bcount);
    cap->len += bcount;
    return bcount;
}

static int dref_real_stream (const char *label, int nch, int frames, int bits)
{
    static unsigned char wire [1 << 20];
    static int32_t pcm [DREF_MAXFRAMES * DREF_MAXCH], out [DREF_MAXFRAMES * DREF_MAXCH];
    WavpackConfig cfg;
    WavpackContext *enc, *dec;
    WavpackStreamReader64 reader;
    dref_mem mem;
    char error [80];
    int wire_len, i, j;
    uint32_t got;

    for (i = 0; i < frames; ++i)
        for (j = 0; j < nch; ++j) {
            int32_t v = ((i * 977 + j * 353) % 12001) - 6000;

            if (nch == 2 && j == 1)
                v = -v / 2 + i * 3;

            pcm [i * nch + j] = v;
        }

    memset (&cfg, 0, sizeof (cfg));
    cfg.bits_per_sample = bits;
    cfg.bytes_per_sample = (bits + 7) / 8;
    cfg.num_channels = nch;
    cfg.channel_mask = (nch == 1) ? 4 : 3;
    cfg.sample_rate = 48000;
    cfg.block_samples = 16;
    cfg.flags = CONFIG_HIGH_FLAG;

    {
        struct dref_capture cap;

        cap.buf = wire;
        cap.len = 0;
        cap.cap = (int) sizeof (wire);
        enc = WavpackOpenFileOutput ((WavpackBlockOutput) dref_capture_block, &cap, NULL);

        if (!enc) {
            printf ("DECORR_REAL_OPEN_FAILED %s\n", label);
            return 0;
        }

        if (!WavpackSetConfiguration64 (enc, &cfg, frames, NULL) ||
            !WavpackPackInit (enc) || !WavpackPackSamples (enc, pcm, (uint32_t) frames) ||
            !WavpackFlushSamples (enc)) {
                printf ("DECORR_REAL_ENCODE_FAILED %s\n", label);
                WavpackCloseFile (enc);
                return 0;
            }

        WavpackCloseFile (enc);
        wire_len = cap.len;
    }

    mem.data = wire;
    mem.length = wire_len;
    mem.pos = 0;
    dref_reader_init (&reader);
    memset (error, 0, sizeof (error));
    dec = WavpackOpenFileInputEx64 (&reader, &mem, NULL, error, 0, 0);

    if (!dec) {
        printf ("DECORR_REAL_DECODE_OPEN_FAILED %s %s\n", label, error);
        return 0;
    }

    got = WavpackUnpackSamples (dec, out, (uint32_t) frames);

    if (got != (uint32_t) frames)
        dref_report_failure (0, -1, -1, 0, "real-frames", (long) got, frames);

    for (i = 0; i < frames * nch; ++i)
        if (out [i] != pcm [i])
            dref_report_failure (0, -1, -1, i / nch, "real-pcm", out [i], pcm [i]);

    if (WavpackGetNumErrors (dec))
        dref_report_failure (0, -1, -1, 0, "real-errors", WavpackGetNumErrors (dec), 0);

    WavpackCloseFile (dec);
    return 1;
}

// A genuine six-channel encoder stream: multichannel files are split into several internal
// streams, so this exercises the spatial stream ordering on the decode side as well.  As with
// the mono/stereo cross-checks it is only a compatibility reference.
static int dref_real_multichannel (int frames)
{
    enum { CH = 6 };
    static unsigned char wire [1 << 20];
    static int32_t pcm [DREF_MAXFRAMES * CH], out [DREF_MAXFRAMES * CH];
    WavpackConfig cfg;
    WavpackContext *enc, *dec;
    WavpackStreamReader64 reader;
    dref_mem mem;
    char error [80];
    int wire_len, i, j;
    uint32_t got;

    for (i = 0; i < frames; ++i)
        for (j = 0; j < CH; ++j)
            pcm [i * CH + j] = ((i * (97 + j * 31) + j * 811) % 40001) - 20000;

    memset (&cfg, 0, sizeof (cfg));
    cfg.bits_per_sample = 24;
    cfg.bytes_per_sample = 3;
    cfg.num_channels = CH;
    cfg.channel_mask = 0x3f;
    cfg.sample_rate = 48000;
    cfg.block_samples = 16;
    cfg.flags = CONFIG_HIGH_FLAG;

    {
        struct dref_capture cap;

        cap.buf = wire;
        cap.len = 0;
        cap.cap = (int) sizeof (wire);
        enc = WavpackOpenFileOutput ((WavpackBlockOutput) dref_capture_block, &cap, NULL);

        if (!enc ||
            !WavpackSetConfiguration64 (enc, &cfg, frames, NULL) ||
            !WavpackPackInit (enc) || !WavpackPackSamples (enc, pcm, (uint32_t) frames) ||
            !WavpackFlushSamples (enc)) {
                printf ("DECORR_REAL_MULTI_ENCODE_FAILED\n");
                if (enc) WavpackCloseFile (enc);
                return 0;
        }

        WavpackCloseFile (enc);
        wire_len = cap.len;
    }

    mem.data = wire;
    mem.length = wire_len;
    mem.pos = 0;
    dref_reader_init (&reader);
    memset (error, 0, sizeof (error));
    dec = WavpackOpenFileInputEx64 (&reader, &mem, NULL, error, 0, 0);

    if (!dec) {
        printf ("DECORR_REAL_MULTI_DECODE_OPEN_FAILED %s\n", error);
        return 0;
    }

    got = WavpackUnpackSamples (dec, out, (uint32_t) frames);

    if (got != (uint32_t) frames)
        dref_report_failure (0, -1, -1, 0, "real-multi-frames", (long) got, frames);

    if (WavpackGetNumChannels (dec) != CH)
        dref_report_failure (0, -1, -1, 0, "real-multi-channels", WavpackGetNumChannels (dec), CH);

    for (i = 0; i < frames * CH; ++i)
        if (out [i] != pcm [i])
            dref_report_failure (0, -1, -1, i / CH, "real-multi-pcm", out [i], pcm [i]);

    if (WavpackGetNumErrors (dec))
        dref_report_failure (0, -1, -1, 0, "real-multi-errors", WavpackGetNumErrors (dec), 0);

    WavpackCloseFile (dec);
    return 1;
}

int main (void)
{
    dref_init_tables ();

    // --- full decode of a three-block stereo chain, all at once and interleaved ----------
    {
        dref_file f;
        int whole = 1000000, pattern [3] = { 1, 7, 17 };

        if (!dref_build_chain_file (&f, 40, 2, 0)) {
            printf ("DECORR_BUILD_FAILED chain-stereo\n");
            return 1;
        }

        if (dref_decode_whole_file (&f, &whole, 1, 1) != (int) f.total_samples)
            dref_report_failure (0, -1, -1, 0, "chain-whole-frames", 0, (long) f.total_samples);

        if (dref_decode_whole_file (&f, pattern, 3, 1) != (int) f.total_samples)
            dref_report_failure (0, -1, -1, 0, "chain-inter-frames", 0, (long) f.total_samples);

        // Both instances run the whole file with an odd step so boundaries are crossed
        // asynchronously between the two decoders.
        dref_run_two_instances (&f, 7);
        dref_file_reset (&f);
    }

    // --- mono chain with a 16/24-bit alternation ------------------------------------------
    {
        dref_file f;
        int pattern [3] = { 1, 7, 17 };

        if (!dref_build_chain_file (&f, 33, 1, 0)) {
            printf ("DECORR_BUILD_FAILED chain-mono\n");
            return 1;
        }

        if (dref_decode_whole_file (&f, pattern, 3, 1) != (int) f.total_samples)
            dref_report_failure (0, -1, -1, 0, "mono-chain-frames", 0, (long) f.total_samples);

        dref_file_reset (&f);
    }

    // --- truncated weight/history metadata (tail padded with zero) ------------------------
    {
        dref_file f;
        dref_plan p;
        int32_t pcm [DREF_MAXFRAMES * DREF_MAXCH];
        int pattern [3] = { 1, 7, 17 };

        memset (&f, 0, sizeof (f));
        dref_make_chain_plan (&p, 0, 36, 2, 0xabcdef01u, 3, 2);
        dref_model_pcm (&p, pcm);

        if (!dref_file_add_block (&f, &p, pcm) || !dref_file_finish (&f)) {
            printf ("DECORR_BUILD_FAILED truncated\n");
            return 1;
        }

        if (dref_decode_whole_file (&f, pattern, 3, 1) != p.frames)
            dref_report_failure (0, -1, -1, 0, "truncated-frames", 0, p.frames);

        dref_file_reset (&f);
    }

    // --- public seek then re-read --------------------------------------------------------
    {
        dref_file f;
        int frames = 44;

        if (!dref_build_chain_file (&f, frames, 2, 0)) {
            printf ("DECORR_BUILD_FAILED seek\n");
            return 1;
        }

        // Seek backward into the second block and read a chunk.
        if (dref_run_seek (&f, frames + 10, 9) != 9)
            dref_report_failure (0, -1, -1, frames + 10, "seek-frames", 0, 9);

        // Seek forward into the third block and read a chunk.
        if (dref_run_seek (&f, 2 * frames + 5, 13) != 13)
            dref_report_failure (0, -1, -1, 2 * frames + 5, "seek-frames2", 0, 13);

        dref_file_reset (&f);
    }

    // --- a single-block chain read one frame at a time, comparing pass history every frame -
    {
        dref_file f;
        dref_plan p;
        int32_t pcm [DREF_MAXFRAMES * DREF_MAXCH];
        int one = 1;

        memset (&f, 0, sizeof (f));
        dref_make_chain_plan (&p, 0, 25, 2, 0x77770001u, 6, 6);
        dref_model_pcm (&p, pcm);

        if (!dref_file_add_block (&f, &p, pcm) || !dref_file_finish (&f)) {
            printf ("DECORR_BUILD_FAILED single-chain\n");
            return 1;
        }

        if (dref_decode_whole_file (&f, &one, 1, 1) != p.frames)
            dref_report_failure (0, -1, -1, 0, "single-chain-frames", 0, p.frames);

        dref_file_reset (&f);
    }

    // --- a chain whose negative-term weights saturate, so removing the +/-1024 clip is
    //     observable in the decoded PCM and the recorded weights -------------------------
    {
        dref_plan p;
        int32_t pcm [DREF_MAXFRAMES * DREF_MAXCH];
        int pattern [3] = { 1, 7, 17 };
        dref_file f;
        int i;

        dref_plan_zero (&p);
        p.nch = 2;
        p.bits = 24;
        p.frames = 40;
        p.block_index = 0;
        p.srate_index = 10;
        p.nterms = 3;
        p.weight_count = 3;
        p.sample_count = 3;
        p.total_samples = p.frames;

        p.terms [0].term = -3; p.terms [0].delta = 7; p.terms [0].weight_A = 1024; p.terms [0].weight_B = -1024;
        p.terms [0].prev_A = 30000; p.terms [0].prev_B = -30000;
        p.terms [1].term = -1; p.terms [1].delta = 7; p.terms [1].weight_A = -1024; p.terms [1].weight_B = 1024;
        p.terms [1].prev_A = -20000; p.terms [1].prev_B = 20000;
        p.terms [2].term = -2; p.terms [2].delta = 7; p.terms [2].weight_A = 1024; p.terms [2].weight_B = -1024;
        p.terms [2].prev_A = 10000; p.terms [2].prev_B = -10000;

        for (i = 0; i < p.frames; ++i) {
            // Same-sign residuals keep driving every weight into its clamp.
            p.residuals [i * 2] = 400 + (i % 5);
            p.residuals [i * 2 + 1] = -400 - (i % 5);
        }

        dref_model_pcm (&p, pcm);

        memset (&f, 0, sizeof (f));

        if (!dref_file_add_block (&f, &p, pcm) || !dref_file_finish (&f)) {
            printf ("DECORR_BUILD_FAILED clip-chain\n");
            return 1;
        }

        if (dref_decode_whole_file (&f, pattern, 3, 1) != p.frames)
            dref_report_failure (0, -1, -1, 0, "clip-chain-frames", 0, p.frames);

        dref_file_reset (&f);
    }

    // --- real encoder mono, stereo and multichannel streams as a compatibility cross-check -
    // These confirm that ordinary encoder output for monophonic, stereophonic and
    // six-channel files round-trips through the same decode path used above.  They are a
    // compatibility check only and do not replace the planned blocks.
    {
        dref_real_stream ("mono", 1, 17, 16);
        dref_real_stream ("stereo", 2, 23, 24);
        dref_real_multichannel (40);
    }

    printf ("DECORR_BLOCKS failures=%d\n", dref_failures);
    dref_print_counts ();
    return dref_failures ? 1 : 0;
}
