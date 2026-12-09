/*
wavinfo: open each WAV the three ways our ingest service does and print what dr_wav reports.

  memory   drwav_init_memory_with_metadata, then read every frame as s16
  stream   drwav_init_with_metadata over a FILE* that can read and seek but cannot report its size
  oneshot  drwav_open_memory_and_read_pcm_frames_s16

All dr_wav allocations go through counting callbacks; "heap" is the largest amount of memory
dr_wav asked for at once (live bytes plus the pending request), including requests that failed.
*/
#define DR_WAV_IMPLEMENTATION
#include "../dr_wav.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { size_t live, peak, calls; } heap_stats;
static heap_stats g_heap;

#define HDR 16
static void note_request(size_t n) { if (g_heap.live + n > g_heap.peak) g_heap.peak = g_heap.live + n; g_heap.calls++; }
static void* cb_malloc(size_t n, void* u)
{
    unsigned char* p;
    (void)u;
    note_request(n);
    if (n > ((size_t)1 << 40)) return NULL;
    p = (unsigned char*)malloc(n + HDR);
    if (p == NULL) return NULL;
    memcpy(p, &n, sizeof(n));
    g_heap.live += n;
    return p + HDR;
}
static void cb_free(void* q, void* u)
{
    size_t n;
    (void)u;
    if (q == NULL) return;
    memcpy(&n, (unsigned char*)q - HDR, sizeof(n));
    g_heap.live -= n;
    free((unsigned char*)q - HDR);
}
static void* cb_realloc(void* q, size_t n, void* u)
{
    size_t old;
    void* r;
    if (q == NULL) return cb_malloc(n, u);
    memcpy(&old, (unsigned char*)q - HDR, sizeof(old));
    r = cb_malloc(n, u);
    if (r == NULL) return NULL;
    memcpy(r, q, old < n ? old : n);
    cb_free(q, u);
    return r;
}
static drwav_allocation_callbacks g_cb = { NULL, cb_malloc, cb_realloc, cb_free };

static size_t file_read(void* u, void* out, size_t n) { return fread(out, 1, n, (FILE*)u); }
static drwav_bool32 file_seek(void* u, int off, drwav_seek_origin o)
{
    int whence = (o == DRWAV_SEEK_SET) ? SEEK_SET : (o == DRWAV_SEEK_CUR) ? SEEK_CUR : -1;
    if (whence < 0) return DRWAV_FALSE;     /* the upload stream has no known end */
    return fseek((FILE*)u, off, whence) == 0;
}

static void report_open(const char* how, drwav* w, drwav_bool32 ok)
{
    drwav_uint64 len = 0, frames = 0, got;
    drwav_int16 buf[4096];
    if (!ok) {
        printf("  %-8s FAIL                                  heap=%zu\n", how, g_heap.peak);
        return;
    }
    drwav_get_length_in_pcm_frames(w, &len);
    while ((got = drwav_read_pcm_frames_s16(w, 4096 / w->channels, buf)) > 0) frames += got;
    printf("  %-8s ok  ch=%u rate=%u length=%llu read=%llu meta=%u  heap=%zu\n", how, w->channels, w->sampleRate,
           (unsigned long long)len, (unsigned long long)frames, w->metadataCount, g_heap.peak);
    drwav_uninit(w);
}

int main(int argc, char** argv)
{
    int i;
    if (argc < 2) { fprintf(stderr, "usage: %s file.wav...\n", argv[0]); return 2; }
    for (i = 1; i < argc; i++) {
        FILE* f = fopen(argv[i], "rb");
        unsigned char* data;
        long size;
        drwav w;
        unsigned ch, rate;
        drwav_uint64 n;
        drwav_int16* pcm;

        if (f == NULL) { perror(argv[i]); continue; }
        fseek(f, 0, SEEK_END); size = ftell(f); fseek(f, 0, SEEK_SET);
        data = (unsigned char*)malloc(size ? (size_t)size : 1);
        if (fread(data, 1, (size_t)size, f) != (size_t)size) { perror(argv[i]); fclose(f); free(data); continue; }
        printf("%s (%ld bytes)\n", argv[i], size);

        memset(&g_heap, 0, sizeof(g_heap));
        report_open("memory", &w, drwav_init_memory_with_metadata(&w, data, (size_t)size, 0, &g_cb));

        memset(&g_heap, 0, sizeof(g_heap));
        fseek(f, 0, SEEK_SET);
        report_open("stream", &w, drwav_init_with_metadata(&w, file_read, file_seek, NULL, f, 0, &g_cb));

        memset(&g_heap, 0, sizeof(g_heap));
        pcm = drwav_open_memory_and_read_pcm_frames_s16(data, (size_t)size, &ch, &rate, &n, &g_cb);
        if (pcm) printf("  %-8s ok  ch=%u rate=%u frames=%llu  heap=%zu\n", "oneshot", ch, rate, (unsigned long long)n, g_heap.peak);
        else     printf("  %-8s FAIL                                  heap=%zu\n", "oneshot", g_heap.peak);
        cb_free(pcm, NULL);

        fclose(f);
        free(data);
    }
    return 0;
}
