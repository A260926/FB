/*
 * FLV reader for the supplied independent h264bsd decoder.
 *
 * Original mode (unchanged CLI used by task_support/run.sh):
 *   decode_flv FILE [FRAMES HASH] | [Y U V]
 *     Full coded-frame pixel hashing with optional flat color assertions.
 *
 * Stitch verification modes (driving logic lives in stitch_decode.h):
 *   decode_flv --boundary FILE
 *     One h264bsd context, one merged configuration record, with
 *     h264bsdFlushBuffer + full drain before every later segment's first
 *     IDR while the previous SPS is still active.
 *   decode_flv --visible FILE
 *     Single-file decode through the same cropping-aware output path, so
 *     visible hashes are directly comparable with boundary mode.
 *
 * This file is test support only; it contains no stitching logic.
 */
#include "stitch_decode.h"

/* ----------------------- original full-frame mode ----------------------- */

static int expected[3] = {-1, -1, -1};
static uint64_t total_hash = 1469598103934665603ULL;
static unsigned frames;

static uint64_t hash_byte(uint64_t h, unsigned char v) {
    return (h ^ v) * 1099511628211ULL;
}

static unsigned drain_full(storage_t *d) {
    u32 id, is_idr, errors, w, h, i, n;
    unsigned char *p;
    unsigned count = 0;
    while ((p = h264bsdNextOutputPicture(d, &id, &is_idr, &errors)) != NULL) {
        uint64_t hash = 1469598103934665603ULL;
        assert(errors == 0);
        w = h264bsdPicWidth(d) * 16;
        h = h264bsdPicHeight(d) * 16;
        assert(w > 0 && h > 0 && w <= 4096 && h <= 4096);
        n = w * h;
        for (i = 0; i < n * 3 / 2; i++) {
            if (expected[0] >= 0)
                assert(p[i] == (unsigned char)
                       expected[i < n ? 0 : (i < n + n / 4 ? 1 : 2)]);
            hash = hash_byte(hash, p[i]);
            total_hash = hash_byte(total_hash, p[i]);
        }
        printf("FRAME %u %ux%u errors=%u hash=%016llx\n",
               frames++, w, h, errors, (unsigned long long)hash);
        count++;
    }
    return count;
}

static void feed_full(storage_t *d, const unsigned char *buf, size_t len) {
    size_t pos = 0;
    unsigned stalls = 0;
    while (pos < len) {
        u32 read = 0, status = h264bsdDecode(d, (u8 *)(buf + pos),
                                             (u32)(len - pos), 0, &read);
        assert(status <= H264BSD_HDRS_RDY && read <= len - pos);
        drain_full(d);
        if (read == 0) { if (++stalls > 4) assert(0); continue; }
        stalls = 0;
        pos += read;
    }
}

static int run_full(const char *path) {
    sd_file *s = sd_load_file(path);
    storage_t d;
    unsigned i;
    assert(s != NULL);
    assert(h264bsdInit(&d, 0) == 0);
    feed_full(&d, s->es, s->es_used);
    for (i = 0; i < s->tag_count; i++)
        feed_full(&d, s->tags[i].data, s->tags[i].size);
    h264bsdFlushBuffer(&d);
    drain_full(&d);
    h264bsdShutdown(&d);
    sd_free(s);
    assert(frames > 0);
    return frames;
}

/* ----------------------- visible / boundary modes ----------------------- */

static int run_visible_mode(const char *path) {
    uint64_t hashes[SD_MAX_TAGS];
    unsigned n = sd_visible_reference(path, hashes, SD_MAX_TAGS);
    unsigned i;
    for (i = 0; i < n; i++)
        printf("FRAME %u visible_hash=%016llx\n", i,
               (unsigned long long)hashes[i]);
    printf("VISIBLE_DECODE_COMPLETE frames=%u\n", n);
    return 0;
}

static int run_boundary_mode(const char *flv, const char *manifest) {
    FILE *f = fopen(manifest, "rb");
    char line[4096];
    unsigned boundaries[SD_MAX_BOUNDARIES];
    unsigned boundary_count = 0, cumulative = 0;
    uint64_t hashes[SD_MAX_TAGS];
    unsigned n, flushes, i;

    assert(f != NULL);
    while (fgets(line, sizeof line, f) != NULL) {
        char *tab = strchr(line, '\t');
        unsigned long dur;
        if (tab == NULL) continue;
        dur = strtoul(tab + 1, NULL, 10);
        assert(dur > 0);
        cumulative += (unsigned)dur;
        assert(boundary_count < SD_MAX_BOUNDARIES);
        /* remember every cumulative offset first; the final total marks the
           stream end, not a segment boundary that needs a flush */
        boundaries[boundary_count++] = cumulative;
    }
    fclose(f);
    assert(boundary_count > 0);
    boundary_count--;

    n = sd_boundary_decode(flv, boundaries, boundary_count, hashes,
                           SD_MAX_TAGS, &flushes);
    for (i = 0; i < n; i++)
        printf("FRAME %u visible_hash=%016llx\n", i,
               (unsigned long long)hashes[i]);
    assert(flushes == boundary_count);
    printf("STITCH_DECODE_COMPLETE frames=%u flushes=%u\n", n, flushes);
    return 0;
}

int main(int argc, char **argv) {
    if (argc == 4 && !strcmp(argv[1], "--boundary"))
        return run_boundary_mode(argv[3], argv[2]); /* FLV, manifest */
    if (argc == 3 && !strcmp(argv[1], "--visible"))
        return run_visible_mode(argv[2]);

    assert(argc == 2 || argc == 4 || argc == 5);
    if (argc == 5) {
        expected[0] = atoi(argv[2]);
        expected[1] = atoi(argv[3]);
        expected[2] = atoi(argv[4]);
    }
    {
        unsigned n = run_full(argv[1]);
        if (argc == 4)
            assert(n == (unsigned)atoi(argv[2]));
        printf("DECODE_COMPLETE frames=%u headers=1 pixels_hash=%016llx\n",
               n, (unsigned long long)total_hash);
        if (argc == 4)
            assert(total_hash == strtoull(argv[3], NULL, 16));
    }
    return 0;
}
