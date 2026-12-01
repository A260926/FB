/*
 * examples/rtm_audit.c -- command-line front end for the read-only RTM
 * write-path analyzer (libudis86/rtm.h).
 *
 * Usage: rtm_audit INPUT.bin OUTPUT.txt
 *
 * The fixed audit profile from task_support/rtm-demo.md is used:
 *   virtual base 0x1000, entry offset 0, all 16 GPRs zero,
 *   one cell { address = 0x2001, value = 3 },
 *   max_states = 4096, max_depth = 8.
 *
 * Output (UTF-8 text, decimal numbers):
 *   COMPLETE <0|1>
 *   TERM <pc-offset> <RAX> <cell-value>
 * for every terminal, sorted by (pc-offset, RAX, cell value).
 *
 * The program only reads the supplied synthetic bytes and never executes
 * them. Analyzer/file failures exit nonzero; an incomplete report exits 2
 * after the report text has been written.
 */
#include "libudis86/rtm.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct term_ref {
    const struct ud_rtm_terminal *t;
};

static int term_ref_cmp(const void *xa, const void *xb)
{
    const struct term_ref *a = (const struct term_ref *) xa;
    const struct term_ref *b = (const struct term_ref *) xb;
    uint64_t rax_a = a->t->gpr[0];
    uint64_t rax_b = b->t->gpr[0];
    uint64_t cell_a = a->t->memory[0];
    uint64_t cell_b = b->t->memory[0];

    if (a->t->pc != b->t->pc) {
        return a->t->pc < b->t->pc ? -1 : 1;
    }
    if (rax_a != rax_b) {
        return rax_a < rax_b ? -1 : 1;
    }
    if (cell_a != cell_b) {
        return cell_a < cell_b ? -1 : 1;
    }
    return 0;
}

static uint8_t *read_file(const char *path, size_t *out_size)
{
    FILE *f;
    long sz;
    uint8_t *buf;
    size_t got;

    f = fopen(path, "rb");
    if (f == NULL) {
        fprintf(stderr, "rtm_audit: cannot open input %s\n", path);
        return NULL;
    }
    if (fseek(f, 0, SEEK_END) != 0 || (sz = ftell(f)) < 0) {
        fprintf(stderr, "rtm_audit: cannot size input %s\n", path);
        fclose(f);
        return NULL;
    }
    rewind(f);
    buf = (uint8_t *) malloc((size_t) sz + 1);
    if (buf == NULL) {
        fprintf(stderr, "rtm_audit: out of memory\n");
        fclose(f);
        return NULL;
    }
    got = fread(buf, 1, (size_t) sz, f);
    if (got != (size_t) sz) {
        fprintf(stderr, "rtm_audit: short read on %s\n", path);
        free(buf);
        fclose(f);
        return NULL;
    }
    fclose(f);
    buf[sz] = 0;
    *out_size = (size_t) sz;
    return buf;
}

int main(int argc, char **argv)
{
    static const struct ud_rtm_cell cell = { 0x2001ULL, 3ULL };
    struct ud_rtm_input in;
    struct ud_rtm_report *r = NULL;
    struct term_ref *refs = NULL;
    uint8_t *code = NULL;
    size_t size = 0;
    FILE *out = NULL;
    size_t i;
    int rc = 0;

    if (argc != 3) {
        fprintf(stderr, "usage: %s INPUT.bin OUTPUT.txt\n",
                argc > 0 ? argv[0] : "rtm_audit");
        return 1;
    }

    code = read_file(argv[1], &size);
    if (code == NULL) {
        return 1;
    }

    memset(&in, 0, sizeof(in));
    in.code = code;
    in.size = size;
    in.entry = 0;
    in.base = 0x1000ULL;
    /* in.gpr[] stays zero. */
    in.cells = &cell;
    in.cell_count = 1;
    in.max_states = 4096;
    in.max_depth = 8;

    if (ud_rtm_analyze(&in, &r) != 0 || r == NULL) {
        fprintf(stderr, "rtm_audit: analyzer failed\n");
        free(code);
        return 1;
    }

    refs = (struct term_ref *) malloc(r->terminal_count ?
                                      r->terminal_count * sizeof(*refs) : 1);
    if (refs == NULL) {
        fprintf(stderr, "rtm_audit: out of memory\n");
        ud_rtm_free(r);
        free(code);
        return 1;
    }
    for (i = 0; i < r->terminal_count; ++i) {
        refs[i].t = &r->terminals[i];
    }
    qsort(refs, r->terminal_count, sizeof(*refs), term_ref_cmp);

    out = fopen(argv[2], "w");
    if (out == NULL) {
        fprintf(stderr, "rtm_audit: cannot open output %s\n", argv[2]);
        free(refs);
        ud_rtm_free(r);
        free(code);
        return 1;
    }

    if (fprintf(out, "COMPLETE %d\n", r->complete ? 1 : 0) < 0) {
        fprintf(stderr, "rtm_audit: write failed\n");
        fclose(out);
        free(refs);
        ud_rtm_free(r);
        free(code);
        return 1;
    }
    for (i = 0; i < r->terminal_count; ++i) {
        const struct ud_rtm_terminal *t = refs[i].t;
        if (fprintf(out, "TERM %zu %llu %llu\n", t->pc,
                    (unsigned long long) t->gpr[0],
                    (unsigned long long) t->memory[0]) < 0) {
            fprintf(stderr, "rtm_audit: write failed\n");
            fclose(out);
            free(refs);
            ud_rtm_free(r);
            free(code);
            return 1;
        }
    }
    if (fclose(out) != 0) {
        fprintf(stderr, "rtm_audit: close failed\n");
        free(refs);
        ud_rtm_free(r);
        free(code);
        return 1;
    }

    if (!r->complete) {
        fprintf(stderr, "rtm_audit: incomplete report (%zu diagnostic(s))\n",
                r->diagnostic_count);
        rc = 2;
    }

    free(refs);
    ud_rtm_free(r);
    free(code);
    return rc;
}
