/*
 * examples/theora_edit.c
 *
 * Command-line entry point for the Ogg/Theora shot-list splicer.
 *
 * Usage:
 *   theora_edit INPUT.ogv OUTPUT.ogv STREAM BEGIN END [STREAM BEGIN END ...]
 *
 * Each STREAM/BEGIN/END triple is one half-open cut [BEGIN, END) on the
 * zero-based frame index of the zero-based logical stream ordinal.
 * Triples are emitted in the order given, so reverse, overlapping and
 * repeated cuts are all honored.  The output is a single fresh Theora
 * stream re-paged with a fixed serial; packet bytes are copied verbatim
 * and the clock is rebased to start at frame 0.
 *
 * Exit status is non-zero if the arguments, input scan, plan preflight or
 * output write fail; a missing/empty output also propagates as failure.
 */
#include <ogg/theora_edit.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

static int parse_u32(const char *s, uint32_t *out)
{
    char *end = NULL;
    long long v;
    if (!s || !*s) return -1;
    v = strtoll(s, &end, 10);
    if (end == s || *end != '\0' || v < 0 || v > 0x7fffffffLL) return -1;
    *out = (uint32_t)v;
    return 0;
}

static int parse_u64(const char *s, uint64_t *out)
{
    char *end = NULL;
    long long v;
    if (!s || !*s) return -1;
    v = strtoll(s, &end, 10);
    if (end == s || *end != '\0' || v < 0) return -1;
    *out = (uint64_t)v;
    return 0;
}

int main(int argc, char **argv)
{
    const char *input_path;
    const char *output_path;
    size_t ncuts;
    ogg_theora_cut *cuts = NULL;
    FILE *in = NULL;
    FILE *out = NULL;
    ogg_theora_plan *plan = NULL;
    int rc = 1;
    size_t i;

    if (argc < 5 || ((argc - 3) % 3) != 0) {
        fprintf(stderr,
                "usage: %s INPUT.ogv OUTPUT.ogv STREAM BEGIN END "
                "[STREAM BEGIN END ...]\n", argv[0]);
        return 2;
    }

    input_path = argv[1];
    output_path = argv[2];
    ncuts = (size_t)(argc - 3) / 3;

    cuts = calloc(ncuts, sizeof(*cuts));
    if (!cuts) {
        fprintf(stderr, "theora_edit: out of memory\n");
        return 1;
    }

    for (i = 0; i < ncuts; ++i) {
        if (parse_u32(argv[3 + 3 * i + 0], &cuts[i].stream) != 0 ||
            parse_u64(argv[3 + 3 * i + 1], &cuts[i].begin) != 0 ||
            parse_u64(argv[3 + 3 * i + 2], &cuts[i].end) != 0) {
            fprintf(stderr, "theora_edit: bad triple at argument %zu: "
                    "'%s %s %s'\n", i + 1,
                    argv[3 + 3 * i], argv[4 + 3 * i], argv[5 + 3 * i]);
            goto done;
        }
    }

    in = fopen(input_path, "rb");
    if (!in) {
        perror(input_path);
        goto done;
    }

    if (ogg_theora_plan_create(in, cuts, ncuts, &plan) != OGG_THEORA_OK ||
        !plan) {
        fprintf(stderr, "theora_edit: failed to build edit plan for %s\n",
                input_path);
        goto done;
    }

    out = fopen(output_path, "wb");
    if (!out) {
        perror(output_path);
        goto done;
    }

    /* Fixed output serial (ASCII "THER"); the library re-pages everything
     * with correct CRCs and continuous page numbers. */
    if (ogg_theora_plan_write(plan, out, (int)0x54484552u) !=
        OGG_THEORA_OK) {
        fprintf(stderr, "theora_edit: write failed for %s\n", output_path);
        goto done;
    }
    if (fflush(out) != 0) {
        perror(output_path);
        goto done;
    }
    if (fclose(out) != 0) {
        out = NULL;
        perror(output_path);
        goto done;
    }
    out = NULL;

    /* The wrapper/verifier independently reopens the file; here we only
     * make sure the result is a non-empty regular output. */
    {
        FILE *check = fopen(output_path, "rb");
        long sz;
        if (!check) { perror(output_path); goto done; }
        if (fseek(check, 0, SEEK_END) != 0 || (sz = ftell(check)) <= 0) {
            fclose(check);
            fprintf(stderr, "theora_edit: output %s is empty\n", output_path);
            goto done;
        }
        fclose(check);
    }

    printf("theora_edit: wrote %s from %zu cut(s)\n", output_path, ncuts);
    rc = 0;

done:
    if (out) fclose(out);
    ogg_theora_plan_destroy(plan);
    if (in) fclose(in);
    free(cuts);
    return rc;
}
