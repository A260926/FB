/* Example: half rate (every other frame) preview decode with seeking.
 *
 * Decodes a stream at half the source sample rate, comparing a read-after-seek
 * suffix against a sequential read of the same mode, and exits 0 when they
 * match. No sound card, no network. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "minimp3_ex.h"

static int check(int cond, const char *msg)
{
    if (!cond)
        fprintf(stderr, "example failure: %s\n", msg);
    return cond;
}

int main(int argc, char **argv)
{
    const char *file = argc > 1 ? argv[1] : "vectors/l3-sin1k0db.bit";
    mp3dec_ex_t seq, seeker;
    mp3d_sample_t *all = NULL, *suffix = NULL;
    size_t got, sgot, channels, total;
    uint64_t target;
    int rc = 1;

    memset(&seq, 0, sizeof(seq));
    memset(&seeker, 0, sizeof(seeker));

    if (!check(mp3dec_ex_open(&seq, file, MP3D_SEEK_TO_SAMPLE | MP3D_HALF_RATE) == 0,
               "open half rate stream"))
        return 1;
    channels = (size_t)seq.info.channels;
    printf("opened %s: hz=%d channels=%d half_samples=%llu\n",
           file, seq.info.hz, seq.info.channels, (unsigned long long)seq.samples);
    if (!check(seq.samples > 0 && channels > 0, "stream has samples"))
        goto done;

    all = (mp3d_sample_t *)malloc(((size_t)seq.samples + 8)*sizeof(*all));
    if (!check(all != NULL, "alloc sequential buffer"))
        goto done;
    total = (size_t)seq.samples;
    got = mp3dec_ex_read(&seq, all, total + 8);
    if (!check(got == total, "sequential read covers the whole stream"))
        goto done;
    mp3dec_ex_close(&seq);

    /* Seek into the middle on a frame boundary, then confirm the suffix matches
       the sequential read. */
    target = ((uint64_t)total/3/channels)*channels;
    if (!check(mp3dec_ex_open(&seeker, file, MP3D_SEEK_TO_SAMPLE | MP3D_HALF_RATE) == 0,
               "reopen for seek"))
        goto done;
    if (!check(mp3dec_ex_seek(&seeker, target) == 0, "seek to half rate position"))
        goto done;
    if (!check(seeker.cur_sample == target, "cursor follows the seek"))
        goto done;

    suffix = (mp3d_sample_t *)malloc((total + 8)*sizeof(*suffix));
    if (!check(suffix != NULL, "alloc suffix buffer"))
        goto done;
    sgot = mp3dec_ex_read(&seeker, suffix, total - target);
    if (!check(sgot == total - target, "suffix length"))
        goto done;
    if (!check(!memcmp(suffix, all + target, sgot*sizeof(*suffix)),
               "seeked suffix matches sequential read"))
        goto done;

    printf("seek to %llu ok, suffix %zu samples matches\n", (unsigned long long)target, sgot);
    rc = 0;
done:
    mp3dec_ex_close(&seeker);
    free(all);
    free(suffix);
    return rc;
}
