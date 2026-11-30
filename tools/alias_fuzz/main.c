/* main.c - command line front end for the alias fuzzing tool.
 *
 *   alias-fuzz generate SEED N     deterministic trace on stdout
 *   alias-fuzz replay FILE         exit 0 clean / 2 mismatch or signal /
 *                                  3 invalid / 4 timeout or infrastructure
 *   alias-fuzz minimize IN OUT     exit 0 only when a replayable reduced
 *                                  witness was written to OUT
 *
 * Normal CLI runs never install an after_op seam. */

#include "af_internal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define AF_CLI_MAX_NODES   4096u
#define AF_CLI_MAX_CANDS   1000000u
#define AF_CLI_TIMEOUT_MS  5000u

static const char *status_name(af_status s)
{
    switch (s) {
        case AF_CLEAN:     return "clean";
        case AF_INVALID:   return "invalid";
        case AF_MISMATCH:  return "mismatch";
        case AF_SIGNAL:    return "signal";
        case AF_TIMEOUT:   return "timeout";
        case AF_INTERNAL:  return "internal";
    }
    return "unknown";
}

static const char *op_name(af_opcode op)
{
    switch (op) {
        case AF_SET: return "set";
        case AF_ADD: return "add";
        case AF_SUB: return "sub";
        case AF_MUL: return "mul";
        case AF_DIV: return "div";
    }
    return "?";
}

static int read_file(const char *path, char **out, size_t *out_len)
{
    FILE *f = fopen(path, "rb");
    char *buf = NULL;
    size_t len = 0, cap = 0;
    int c;
    if (f == NULL) return -1;
    while ((c = fgetc(f)) != EOF) {
        if (len + 2u > cap) {
            size_t ncap = cap ? cap * 2u : 4096u;
            char *nb = realloc(buf, ncap);
            if (nb == NULL) { free(buf); fclose(f); return -1; }
            buf = nb; cap = ncap;
        }
        buf[len++] = (char)c;
    }
    if (ferror(f)) { free(buf); fclose(f); return -1; }
    fclose(f);
    if (buf == NULL) {
        buf = malloc(1);
        if (buf == NULL) return -1;
    }
    buf[len] = '\0';
    *out = buf;
    *out_len = len;
    return 0;
}

static int write_file(const char *path, const char *buf, size_t len)
{
    FILE *f = fopen(path, "wb");
    if (f == NULL) return -1;
    if ((len > 0) && (fwrite(buf, 1, len, f) != len)) { fclose(f); return -1; }
    if (fclose(f) != 0) return -1;
    return 0;
}

static int parse_u64_arg(const char *s, uint64_t *out)
{
    uint64_t v = 0;
    const char *p = s;
    if (*p == '\0') return -1;
    while (*p) {
        if ((*p < '0') || (*p > '9')) return -1;
        if (v > (UINT64_MAX - (uint64_t)(*p - '0')) / 10u) return -1;
        v = v * 10u + (uint64_t)(*p - '0');
        ++p;
    }
    *out = v;
    return 0;
}

static int cmd_generate(int argc, char **argv)
{
    uint64_t seed;
    uint64_t nodes64;
    size_t nodes;
    char *text = NULL;
    size_t len = 0;
    if (argc != 4) { fprintf(stderr, "usage: alias-fuzz generate SEED N\n"); return 4; }
    if (parse_u64_arg(argv[2], &seed) != 0) { fprintf(stderr, "bad seed\n"); return 4; }
    if (parse_u64_arg(argv[3], &nodes64) != 0) { fprintf(stderr, "bad node count\n"); return 4; }
    if ((nodes64 < 1u) || (nodes64 > 4096u)) {
        fprintf(stderr, "node count must be in 1..4096\n");
        return 4;
    }
    nodes = (size_t)nodes64;
    if (af_generate(seed, nodes, &text, &len) != 0) {
        fprintf(stderr, "generation failed\n");
        return 4;
    }
    if (fwrite(text, 1, len, stdout) != len) { af_free(text); return 4; }
    af_free(text);
    return 0;
}

static int cmd_replay(int argc, char **argv)
{
    char *text = NULL;
    size_t len = 0;
    af_options opt;
    af_result res;
    if (argc != 3) { fprintf(stderr, "usage: alias-fuzz replay FILE\n"); return 4; }
    if (read_file(argv[2], &text, &len) != 0) {
        fprintf(stderr, "cannot read %s\n", argv[2]);
        return 4;
    }
    opt.max_nodes = AF_CLI_MAX_NODES;
    opt.max_candidates = AF_CLI_MAX_CANDS;
    opt.timeout_ms = AF_CLI_TIMEOUT_MS;
    opt.after_op = NULL;
    opt.user = NULL;
    if (af_replay(text, len, &opt, &res) != 0) {
        af_free(text);
        fprintf(stderr, "replay infrastructure failure\n");
        return 4;
    }
    af_free(text);

    fprintf(stderr, "replay status=%s node=%llu op=%s role=%u alias=0x%x",
            status_name(res.status),
            (unsigned long long)res.node, op_name(res.op),
            res.role, res.alias_mask);
    if (res.status == AF_SIGNAL) fprintf(stderr, " signal=%d", res.signal);
    fprintf(stderr, " checked=%zu\n", res.checked_nodes);

    switch (res.status) {
        case AF_CLEAN:    return 0;
        case AF_MISMATCH:
        case AF_SIGNAL:   return 2;
        case AF_INVALID:  return 3;
        case AF_TIMEOUT:
        case AF_INTERNAL: return 4;
    }
    return 4;
}

static int cmd_minimize(int argc, char **argv)
{
    char *text = NULL, *out_text = NULL;
    size_t len = 0, out_len = 0;
    af_options opt;
    af_result res;
    int rc;
    if (argc != 4) { fprintf(stderr, "usage: alias-fuzz minimize IN OUT\n"); return 4; }
    if (read_file(argv[2], &text, &len) != 0) {
        fprintf(stderr, "cannot read %s\n", argv[2]);
        return 4;
    }
    opt.max_nodes = AF_CLI_MAX_NODES;
    opt.max_candidates = AF_CLI_MAX_CANDS;
    opt.timeout_ms = AF_CLI_TIMEOUT_MS;
    opt.after_op = NULL;
    opt.user = NULL;

    rc = af_minimize(text, len, &opt, &out_text, &out_len, &res);
    af_free(text);
    if (rc != 0) {
        fprintf(stderr, "minimize rejected target status=%s\n",
                status_name(res.status));
        return 4;
    }
    if (write_file(argv[3], out_text, out_len) != 0) {
        af_free(out_text);
        fprintf(stderr, "cannot write %s\n", argv[3]);
        return 4;
    }
    af_free(out_text);
    fprintf(stderr,
            "minimize status=%s minimal=%d candidates=%zu node=%llu op=%s role=%u alias=0x%x\n",
            status_name(res.status), res.minimal, res.candidates,
            (unsigned long long)res.node, op_name(res.op),
            res.role, res.alias_mask);
    return 0;
}

int main(int argc, char **argv)
{
    if (argc < 2) {
        fprintf(stderr,
                "usage: alias-fuzz generate SEED N | replay FILE | minimize IN OUT\n");
        return 4;
    }
    if (strcmp(argv[1], "generate") == 0) return cmd_generate(argc, argv);
    if (strcmp(argv[1], "replay") == 0)   return cmd_replay(argc, argv);
    if (strcmp(argv[1], "minimize") == 0) return cmd_minimize(argc, argv);
    fprintf(stderr, "unknown command %s\n", argv[1]);
    return 4;
}
