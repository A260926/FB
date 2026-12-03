/*
 * contract.c - task contract tests for testsuite/abi-fuzz.
 *
 * Registers the three groups required by task_support/driver.c and
 * task_support/run.sh:
 *   abi_oracle  - real generated cases: independent layout cross-check
 *                 and both ABI directions; seeded campaign; same-seed
 *                 reproduction; directory migration; normal cases are OK;
 *                 the unchanged task_support aggregate controls run.
 *   abi_replay  - case save/load fidelity, deterministic codegen, CLI
 *                 --replay on files/directories and error handling.
 *   abi_reduce  - deterministic reduction against the real oracle for a
 *                 normal case (no failure), and against a test-dedicated
 *                 peer that injects a field mismatch or a concrete
 *                 subprocess signal: witnesses are left as packages and
 *                 reduced with identity/signal preservation, and the
 *                 reduced peer package survives directory migration.
 *
 * This file must not define main(); task_support/driver.c provides it.
 */
#include "task_support/check.h"
#include "abi_fuzz.h"

#include <dirent.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <signal.h>
#include <unistd.h>

/* ------------------------------------------------------------------ */
/* Small test helpers                                                  */
/* ------------------------------------------------------------------ */

static char g_root[1024];
static unsigned g_seq;

static const char *tc_root(void)
{
    if (!g_root[0]) {
        const char *t = getenv("TMPDIR");
        snprintf(g_root, sizeof g_root, "%s/af-contract-%ld",
                 (t && *t) ? t : "/tmp", (long)getpid());
        af_mkdir_p(g_root);
    }
    return g_root;
}

/* Create and return a unique per-test directory under the temp root. */
static void tc_dir(const char *name, char *buf, size_t cap)
{
    snprintf(buf, cap, "%s/%s-%u", tc_root(), name, ++g_seq);
    af_mkdir_p(buf);
}

static int tc_run_file(const char *path, const char *log, int timeout_ms)
{
    const char *argv[] = { path, NULL };
    af_proc_result pr;
    if (af_run_capture(argv, NULL, log, timeout_ms, &pr) != 0) return -1;
    if (pr.spawn_failed) return -2;
    if (pr.signaled) return 128 + pr.signo;
    return pr.exit_code;
}

static int tc_file_contains(const char *path, const char *needle)
{
    char *buf = NULL;
    size_t len = 0;
    int ok = 0;
    if (af_file_read(path, &buf, &len) == 0 && buf) {
        ok = strstr(buf, needle) != NULL;
        free(buf);
    }
    return ok;
}

/* List <camp>/cases/<entry>/case.abi paths, sorted. */
static int tc_list_case_files(const char *camp, char ***out, size_t *n)
{
    char dir[1400];
    DIR *d;
    struct dirent *de;
    char **paths = NULL;
    size_t cnt = 0, cap = 0;
    snprintf(dir, sizeof dir, "%s/cases", camp);
    d = opendir(dir);
    if (!d) return -1;
    while ((de = readdir(d)) != NULL) {
        char cp[1500];
        struct stat st;
        if (!strcmp(de->d_name, ".") || !strcmp(de->d_name, "..")) continue;
        snprintf(cp, sizeof cp, "%s/%s/case.abi", dir, de->d_name);
        if (stat(cp, &st) == 0 && S_ISREG(st.st_mode)) {
            if (cnt == cap) { cap = cap ? cap * 2 : 16;
                paths = (char **)realloc(paths, cap * sizeof *paths); }
            paths[cnt++] = strdup(cp);
        }
    }
    closedir(d);
    /* Simple insertion sort (small counts). */
    for (size_t i = 1; i < cnt; ++i) {
        char *key = paths[i];
        size_t j = i;
        while (j > 0 && strcmp(paths[j - 1], key) > 0) {
            paths[j] = paths[j - 1];
            --j;
        }
        paths[j] = key;
    }
    *out = paths;
    *n = cnt;
    return 0;
}

static int tc_files_equal(const char *a, const char *b)
{
    char *xa = NULL, *xb = NULL;
    size_t na = 0, nb = 0;
    int eq = 0;
    if (af_file_read(a, &xa, &na) == 0 && af_file_read(b, &xb, &nb) == 0)
        eq = (na == nb && memcmp(xa, xb, na) == 0);
    free(xa); free(xb);
    return eq;
}

static int tc_dir_entry_count(const char *dir)
{
    DIR *d = opendir(dir);
    struct dirent *de;
    int n = 0;
    if (!d) return -1;
    while ((de = readdir(d)) != NULL)
        if (strcmp(de->d_name, ".") && strcmp(de->d_name, "..")) ++n;
    closedir(d);
    return n;
}

/* ------------------------------------------------------------------ */
/* Test-dedicated peer: a tiny C program with an injected fault.       */
/* ------------------------------------------------------------------ */

static const char *FAKE_PEER_SRC =
"#include <stdio.h>\n"
"#include <stdlib.h>\n"
"#include <string.h>\n"
"#include <signal.h>\n"
"#include <unistd.h>\n"
"int main(int argc, char **argv) {\n"
"  const char *mode = getenv(\"AF_FAULT_MODE\");\n"
"  const char *id = getenv(\"AF_FAULT_ID\");\n"
"  const char *cat = getenv(\"AF_FAULT_CAT\");\n"
"  const char *sigS = getenv(\"AF_FAULT_SIG\");\n"
"  int sig = sigS ? atoi(sigS) : 11;\n"
"  (void)argc; (void)argv;\n"
"  printf(\"AFREPORT 1\\nAFCASE fake-peer\\n\");\n"
"  fflush(stdout);\n"
"  if (mode && !strcmp(mode, \"signal\")) { raise(sig); _exit(1); }\n"
"  if (mode && !strcmp(mode, \"field\")) {\n"
"    printf(\"AFDIFF category=%s dir=call id=%s path=%s \"\n"
"           \"want=0123456789abcdef got=fedcba9876543210\\n\",\n"
"           cat ? cat : \"ret\", id ? id : \"UNKNOWN\",\n"
"           id ? id : \"UNKNOWN\");\n"
"    printf(\"AFOKDIR dir=call checks=1\\nAFDONE checks=1\\n\");\n"
"    return 0;\n"
"  }\n"
"  printf(\"AFOKDIR dir=call checks=0\\nAFDONE checks=0\\n\");\n"
"  return 0;\n"
"}\n";

struct fake_ctx {
    const char *peer;
    const char *mode;
    const char *id;
    const char *cat;
    int sig;
};

static int fake_runner(const af_case *c, const char *workdir, void *user,
                       af_verdict *v)
{
    struct fake_ctx *fx = (struct fake_ctx *)user;
    char casepath[1500], logpath[1500], sigbuf[16];
    const char *argv[3];
    af_proc_result pr;
    char *log = NULL;
    size_t len = 0;

    snprintf(casepath, sizeof casepath, "%s/case.abi", workdir);
    snprintf(logpath, sizeof logpath, "%s/fake-peer.log", workdir);
    setenv("AF_FAULT_MODE", fx->mode ? fx->mode : "", 1);
    if (fx->id) setenv("AF_FAULT_ID", fx->id, 1);
    else unsetenv("AF_FAULT_ID");
    if (fx->cat) setenv("AF_FAULT_CAT", fx->cat, 1);
    else unsetenv("AF_FAULT_CAT");
    snprintf(sigbuf, sizeof sigbuf, "%d", fx->sig);
    setenv("AF_FAULT_SIG", sigbuf, 1);

    argv[0] = fx->peer;
    argv[1] = casepath;
    argv[2] = NULL;
    if (af_run_capture(argv, workdir, logpath, 15000, &pr) != 0) {
        af_verdict_init(v);
        v->cat = AF_CAT_TOOL;
        return 0;
    }
    if (af_file_read(logpath, &log, &len) == 0) {
        af_classify_report(c, log, &pr, v);
        free(log);
    } else {
        af_classify_report(c, "", &pr, v);
    }
    return 0;
}

static int build_fake_peer(const char *dir, char *peer_out, size_t cap)
{
    char src[1500], log[1500];
    const char *cc = af_cc();
    af_proc_result pr;
    const char *av[8];
    snprintf(src, sizeof src, "%s/fake_peer.c", dir);
    snprintf(peer_out, cap, "%s/fake-peer", dir);
    snprintf(log, sizeof log, "%s/fake-compile.log", dir);
    if (af_file_write_str(src, FAKE_PEER_SRC) != 0) return -1;
    av[0] = cc; av[1] = "-std=c11"; av[2] = "-O1"; av[3] = "-o";
    av[4] = peer_out; av[5] = src; av[6] = NULL;
    if (af_run_capture(av, dir, log, 60000, &pr) != 0) return -1;
    if (!pr.exited || pr.exit_code != 0) return -1;
    return af_chmod_x(peer_out);
}

/* Write a self-contained replay script for the fake peer package. */
static void write_fake_replay_script(const char *outdir, const char *ident,
                                     const char *cat)
{
    char path[1500];
    FILE *f;
    snprintf(path, sizeof path, "%s/replay-peer.sh", outdir);
    f = fopen(path, "wb");
    if (!f) return;
    fprintf(f, "#!/bin/sh\n");
    fprintf(f, "HERE=$(CDPATH= cd -- \"$(dirname -- \"$0\")\" && pwd)\n");
    fprintf(f, "AF_FAULT_MODE=field AF_FAULT_ID='%s' AF_FAULT_CAT='%s' "
               "\"$HERE/fake-peer\" \"$HERE/case.abi\" "
               "> \"$HERE/peer-replay.log\" 2>&1\n", ident, cat);
    fprintf(f, "grep -q '^AFDIFF category=%s' \"$HERE/peer-replay.log\"\n", cat);
    fclose(f);
    af_chmod_x(path);
}

/* ------------------------------------------------------------------ */
/* abi_oracle group                                                    */
/* ------------------------------------------------------------------ */

static int tc_oracle_fixed_archetypes(void)
{
    char dir[1400];
    tc_dir("oracle-fixed", dir, sizeof dir);
    for (unsigned i = 0; i < AF_FIXED_COUNT; ++i) {
        af_case c;
        af_oracle_result r;
        char cdir[1500];
        af_case_init(&c);
        TASK_CHECK(af_build_fixed(i, &c) == 0);
        snprintf(cdir, sizeof cdir, "%s/case-%u", dir, i);
        memset(&r, 0, sizeof r);
        TASK_CHECK(af_oracle_run(&c, cdir, &r) == 0);
        if (r.v.cat != AF_CAT_OK) {
            fprintf(stderr, "fixed %u (%s) category=%s dir=%s id=%s path=%s "
                    "detail=%s\n", i, af_fixed_name(i),
                    af_cat_name(r.v.cat), af_dir_name(r.v.dir),
                    r.v.identity, r.v.path, r.v.detail);
        }
        TASK_CHECK(r.v.cat == AF_CAT_OK);
        TASK_CHECK(r.call_ran && r.closure_ran);
        TASK_CHECK(r.leaf_checks > 0);
        TASK_CHECK(r.report != NULL);
        if (i == 0) {
            /* The original nested-float regression shape: B is 12 bytes,
             * align 4; inner A leaves at 4 and 8 (compiler facts). */
            TASK_CHECK(strstr(r.report, "NL BB 12 4") != NULL);
            TASK_CHECK(strstr(r.report, "NL BA 8 4") != NULL);
            TASK_CHECK(strstr(r.report, "NO P1/BB/BX 0") != NULL);
            TASK_CHECK(strstr(r.report, "NO P1/BB/BA/BA1 4") != NULL);
            TASK_CHECK(strstr(r.report, "NO P1/BB/BA/BA2 8") != NULL);
            TASK_CHECK(strstr(r.report, "NO RET/RBB/RBX 0") != NULL);
            TASK_CHECK(strstr(r.report, "NO RET/RBB/RBA/RBA1 4") != NULL);
            TASK_CHECK(strstr(r.report, "NO RET/RBB/RBA/RBA2 8") != NULL);
        }
        af_oracle_result_free(&r);
        af_case_free(&c);
    }
    return 0;
}

static int tc_oracle_seeded_campaign(void)
{
    char dir[1400], camp[1500];
    af_campaign_summary sum;
    tc_dir("oracle-campaign", dir, sizeof dir);
    snprintf(camp, sizeof camp, "%s/camp", dir);
    memset(&sum, 0, sizeof sum);
    TASK_CHECK(af_campaign_run(20261204ULL, 10, camp, &sum) == 0);
    TASK_CHECK(sum.cases == 10);
    TASK_CHECK(sum.ok == 10);
    TASK_CHECK(sum.findings == 0);
    TASK_CHECK(sum.errors == 0);
    return 0;
}

static int tc_oracle_same_seed_repro(void)
{
    char dir[1400], a[1500], b[1500];
    af_campaign_summary sa, sb;
    char **pa = NULL, **pb = NULL;
    size_t na = 0, nb = 0;
    tc_dir("oracle-repro", dir, sizeof dir);
    snprintf(a, sizeof a, "%s/A", dir);
    snprintf(b, sizeof b, "%s/B", dir);
    memset(&sa, 0, sizeof sa); memset(&sb, 0, sizeof sb);
    TASK_CHECK(af_campaign_run(424242ULL, 10, a, &sa) == 0);
    TASK_CHECK(af_campaign_run(424242ULL, 10, b, &sb) == 0);
    TASK_CHECK(sa.cases == 10 && sb.cases == 10);
    TASK_CHECK(tc_list_case_files(a, &pa, &na) == 0);
    TASK_CHECK(tc_list_case_files(b, &pb, &nb) == 0);
    TASK_CHECK(na == 10 && nb == 10);
    for (size_t i = 0; i < na; ++i) {
        /* Same ordered case names under the two campaign roots. */
        char rel[600];
        const char *baseA = strstr(pa[i], "/cases/");
        const char *baseB = strstr(pb[i], "/cases/");
        TASK_CHECK(baseA && baseB);
        snprintf(rel, sizeof rel, "%s", baseA);
        TASK_CHECK(strcmp(rel, baseB) == 0);
        TASK_CHECK(tc_files_equal(pa[i], pb[i]));
    }
    for (size_t i = 0; i < na; ++i) free(pa[i]);
    for (size_t i = 0; i < nb; ++i) free(pb[i]);
    free(pa); free(pb);
    return 0;
}

static int tc_oracle_migration_replay(void)
{
    char dir[1400], src[1500], moved[1500], movedcase[1600];
    char **paths = NULL;
    size_t n = 0;
    tc_dir("oracle-migrate", dir, sizeof dir);
    snprintf(src, sizeof src, "%s/camp", dir);
    TASK_CHECK(af_campaign_run(777ULL, 9, src, &(af_campaign_summary){0}) == 0);
    TASK_CHECK(tc_list_case_files(src, &paths, &n) == 0);
    TASK_CHECK(n == 9);
    snprintf(moved, sizeof moved, "%s/moved-case", dir);
    af_mkdir_p(moved);
    snprintf(movedcase, sizeof movedcase, "%s/case.abi", moved);
    TASK_CHECK(af_copy_file(paths[0], movedcase) == 0);
    for (size_t i = 0; i < n; ++i) free(paths[i]);
    free(paths);
    /* Replay the bare case file from its new directory via the CLI. */
    char *av[] = { "abi-fuzz", "--replay", movedcase, NULL };
    TASK_CHECK(af_cli_main(3, av) == 0);
    char worker[1600];
    snprintf(worker, sizeof worker, "%s/replay-work/worker", moved);
    struct stat st;
    TASK_CHECK(stat(worker, &st) == 0 && S_ISREG(st.st_mode));
    return 0;
}

static int tc_oracle_normal_not_failure(void)
{
    char dir[1400], out[1500], summary[1600], findings[1500];
    tc_dir("oracle-normal", dir, sizeof dir);
    snprintf(out, sizeof out, "%s/campaign", dir);
    char *av[] = { "abi-fuzz", "--seed", "7", "--cases", "9",
                   "--out", out, NULL };
    TASK_CHECK(af_cli_main(7, av) == 0);
    snprintf(summary, sizeof summary, "%s/summary.txt", out);
    TASK_CHECK(tc_file_contains(summary, "cases=9 ok=9 findings=0"));
    snprintf(findings, sizeof findings, "%s/findings", out);
    TASK_CHECK(tc_dir_entry_count(findings) == 0);
    /* CLI replay of one campaign case also reports OK. */
    char **paths = NULL;
    size_t n = 0;
    TASK_CHECK(tc_list_case_files(out, &paths, &n) == 0 && n == 9);
    char *rav[] = { "abi-fuzz", "--replay", paths[0], NULL };
    TASK_CHECK(af_cli_main(3, rav) == 0);
    for (size_t i = 0; i < n; ++i) free(paths[i]);
    free(paths);
    return 0;
}

static int tc_oracle_upstream_controls(void)
{
    const char *root = af_repo_root();
    char base[1600], up[1600], logb[1600], logu[1600];
    char dir[1400];
    tc_dir("oracle-upstream", dir, sizeof dir);
    snprintf(base, sizeof base, "%s/.task-build/baseline", root);
    snprintf(up, sizeof up, "%s/.task-build/upstream-nested", root);
    snprintf(logb, sizeof logb, "%s/baseline.log", dir);
    snprintf(logu, sizeof logu, "%s/upstream.log", dir);
    TASK_CHECK(access(base, X_OK) == 0);
    TASK_CHECK(access(up, X_OK) == 0);
    TASK_CHECK(tc_run_file(base, logb, 30000) == 0);
    TASK_CHECK(tc_run_file(up, logu, 30000) == 0);
    TASK_CHECK(tc_file_contains(logb, "LIBFFI_BASELINE"));
    TASK_CHECK(tc_file_contains(logb, "guards=ok"));
    TASK_CHECK(tc_file_contains(logu, "36.875 43.75 44.375"));
    return 0;
}

/* ------------------------------------------------------------------ */
/* abi_replay group                                                    */
/* ------------------------------------------------------------------ */

static int tc_replay_save_load(void)
{
    char dir[1400], cp[1500];
    af_case c, c2;
    af_oracle_result r;
    tc_dir("replay-saveload", dir, sizeof dir);
    af_case_init(&c);
    TASK_CHECK(af_build_fixed(3, &c) == 0); /* class split */
    snprintf(cp, sizeof cp, "%s/case.abi", dir);
    TASK_CHECK(af_case_write(&c, cp) == 0);
    af_case_init(&c2);
    TASK_CHECK(af_case_read(cp, &c2) == 0);
    TASK_CHECK(c2.nparams == c.nparams);
    TASK_CHECK(c2.nrules == c.nrules);
    TASK_CHECK(c2.nin == c.nin);
    TASK_CHECK(c2.nout == c.nout);
    TASK_CHECK(strcmp(c2.caseid, c.caseid) == 0);
    memset(&r, 0, sizeof r);
    TASK_CHECK(af_oracle_run(&c2, dir, &r) == 0);
    TASK_CHECK(r.v.cat == AF_CAT_OK);
    TASK_CHECK(r.call_ran && r.closure_ran);
    af_oracle_result_free(&r);
    af_case_free(&c2);
    af_case_free(&c);
    return 0;
}

static int tc_replay_codegen_deterministic(void)
{
    char dir[1400], d1[1500], d2[1500];
    af_case c;
    af_oracle_result r1, r2;
    tc_dir("replay-codegen", dir, sizeof dir);
    af_case_init(&c);
    TASK_CHECK(af_build_fixed(4, &c) == 0); /* mixed nested */
    snprintf(d1, sizeof d1, "%s/run1", dir);
    snprintf(d2, sizeof d2, "%s/run2", dir);
    memset(&r1, 0, sizeof r1); memset(&r2, 0, sizeof r2);
    TASK_CHECK(af_oracle_run(&c, d1, &r1) == 0);
    TASK_CHECK(af_oracle_run(&c, d2, &r2) == 0);
    TASK_CHECK(r1.v.cat == AF_CAT_OK && r2.v.cat == AF_CAT_OK);
    {
        char a[1600], b[1600];
        snprintf(a, sizeof a, "%s/af_native.c", d1);
        snprintf(b, sizeof b, "%s/af_native.c", d2);
        TASK_CHECK(tc_files_equal(a, b));
        snprintf(a, sizeof a, "%s/af_worker.c", d1);
        snprintf(b, sizeof b, "%s/af_worker.c", d2);
        TASK_CHECK(tc_files_equal(a, b));
        snprintf(a, sizeof a, "%s/case.abi", d1);
        snprintf(b, sizeof b, "%s/case.abi", d2);
        TASK_CHECK(tc_files_equal(a, b));
    }
    af_oracle_result_free(&r1);
    af_oracle_result_free(&r2);
    af_case_free(&c);
    return 0;
}

static int tc_replay_cli_modes(void)
{
    char dir[1400], cp[1500];
    af_case c;
    tc_dir("replay-cli", dir, sizeof dir);
    af_case_init(&c);
    TASK_CHECK(af_build_fixed(8, &c) == 0); /* zero-param scalar */
    snprintf(cp, sizeof cp, "%s/case.abi", dir);
    TASK_CHECK(af_case_write(&c, cp) == 0);
    /* Directory argument (finds case.abi inside). */
    char *av1[] = { "abi-fuzz", "--replay", dir, NULL };
    TASK_CHECK(af_cli_main(3, av1) == 0);
    /* Missing case is a usage/load error, not a crash. */
    char *av2[] = { "abi-fuzz", "--replay",
                    "/nonexistent/af-fuzz-contract/case.abi", NULL };
    TASK_CHECK(af_cli_main(3, av2) == 2);
    char *av3[] = { "abi-fuzz", "--help", NULL };
    TASK_CHECK(af_cli_main(2, av3) == 0);
    af_case_free(&c);
    return 0;
}

/* ------------------------------------------------------------------ */
/* abi_reduce group                                                    */
/* ------------------------------------------------------------------ */

/* Exercise the real failure-package writer and its movable replay.sh
 * using a real (green) case plus a synthetic RET verdict: the package
 * must contain sources/case/meta/first-diff, pass shell syntax, and its
 * replay entry must run from a copied directory. */
static int tc_replay_finding_package(void)
{
    char dir[1400], src[1500], pkg[1600], moved[1600];
    char script[1700], log[1700], movedscript[1700], movedlog[1700];
    af_case c;
    af_oracle_result r;
    af_verdict fakev;
    af_proc_result pr;
    struct stat st;
    tc_dir("replay-package", dir, sizeof dir);
    snprintf(src, sizeof src, "%s/src-run", dir);
    snprintf(pkg, sizeof pkg, "%s/finding-pkg", dir);
    af_case_init(&c);
    TASK_CHECK(af_build_fixed(0, &c) == 0);
    memset(&r, 0, sizeof r);
    TASK_CHECK(af_oracle_run(&c, src, &r) == 0);
    TASK_CHECK(r.v.cat == AF_CAT_OK);
    af_oracle_result_free(&r);

    /* Synthesize the recorded failure classification for the package. */
    memset(&r, 0, sizeof r);
    af_verdict_init(&fakev);
    fakev.cat = AF_CAT_RET;
    fakev.dir = AF_DIR_CALL;
    snprintf(fakev.identity, sizeof fakev.identity, "RBX");
    snprintf(fakev.path, sizeof fakev.path, "RET/RBB/RBX offset leaf");
    snprintf(fakev.want, sizeof fakev.want, "36875000");
    snprintf(fakev.got, sizeof fakev.got, "00000000");
    r.v = fakev;
    TASK_CHECK(af_write_finding_package(&c, &r, src, pkg) == 0);

    {
        char p[1700];
        snprintf(p, sizeof p, "%s/case.abi", pkg);
        TASK_CHECK(stat(p, &st) == 0);
        snprintf(p, sizeof p, "%s/af_native.c", pkg);
        TASK_CHECK(stat(p, &st) == 0);
        snprintf(p, sizeof p, "%s/af_worker.c", pkg);
        TASK_CHECK(stat(p, &st) == 0);
        snprintf(p, sizeof p, "%s/af_types.h", pkg);
        TASK_CHECK(stat(p, &st) == 0);
        snprintf(p, sizeof p, "%s/meta.txt", pkg);
        TASK_CHECK(stat(p, &st) == 0);
        snprintf(p, sizeof p, "%s/first_diff.txt", pkg);
        TASK_CHECK(stat(p, &st) == 0);
        TASK_CHECK(tc_file_contains(p, "category=ret"));
        TASK_CHECK(tc_file_contains(p, "identity=RBX"));
        snprintf(p, sizeof p, "%s/replay.sh", pkg);
        TASK_CHECK(stat(p, &st) == 0 && (st.st_mode & S_IXUSR));
        TASK_CHECK(tc_file_contains(p, "AF_FUZZ_TOOL="));
        /* Shell syntax check. */
        const char *sh[] = { "/bin/sh", "-n", p, NULL };
        snprintf(log, sizeof log, "%s/sh-n.log", dir);
        TASK_CHECK(af_run_capture(sh, NULL, log, 10000, &pr) == 0);
        TASK_CHECK(pr.exited && pr.exit_code == 0);
        /* Run the replay entry in place (the bundled case is green). */
        snprintf(script, sizeof script, "%s/replay.sh", pkg);
        snprintf(log, sizeof log, "%s/replay-run.log", dir);
        const char *av[] = { script, NULL };
        TASK_CHECK(af_run_capture(av, pkg, log, 120000, &pr) == 0);
        TASK_CHECK(pr.exited && pr.exit_code == 0);
        TASK_CHECK(tc_file_contains(log, "REPLAY_VERDICT"));
        TASK_CHECK(tc_file_contains(log, "category=ok"));
    }

    /* Move the whole package to another directory and run it again. */
    snprintf(moved, sizeof moved, "%s/moved-pkg", dir);
    TASK_CHECK(af_copy_tree(pkg, moved) == 0);
    snprintf(movedscript, sizeof movedscript, "%s/replay.sh", moved);
    snprintf(movedlog, sizeof movedlog, "%s/moved-replay.log", dir);
    const char *av2[] = { movedscript, NULL };
    TASK_CHECK(af_run_capture(av2, moved, movedlog, 120000, &pr) == 0);
    TASK_CHECK(pr.exited && pr.exit_code == 0);
    TASK_CHECK(tc_file_contains(movedlog, "REPLAY_VERDICT"));
    TASK_CHECK(tc_file_contains(movedlog, "category=ok"));

    af_case_free(&c);
    return 0;
}

static int tc_reduce_fake_field(void)
{
    char dir[1400], rf[1500], out[1600], peer[1600];
    af_case c;
    af_reduce_opts opts;
    af_reduce_stats st;
    struct fake_ctx fx;
    const char *target;
    char moved[1600], movedscript[1700], movedlog[1700];
    af_proc_result pr;

    tc_dir("reduce-field", dir, sizeof dir);
    snprintf(rf, sizeof rf, "%s/witness", dir);
    af_mkdir_p(rf);
    snprintf(out, sizeof out, "%s/reduced", rf);
    TASK_CHECK(build_fake_peer(rf, peer, sizeof peer) == 0);

    af_case_init(&c);
    TASK_CHECK(af_build_fixed(0, &c) == 0); /* baseline B */
    TASK_CHECK(c.nout > 0);
    target = c.out[0].ident; /* first return leaf identity, e.g. RBX */
    TASK_CHECK(target[0] != 0);

    memset(&fx, 0, sizeof fx);
    fx.peer = peer;
    fx.mode = "field";
    fx.id = target;
    fx.cat = "ret";
    fx.sig = 11;

    memset(&opts, 0, sizeof opts);
    opts.outdir = out;
    opts.runner = fake_runner;
    opts.user = &fx;
    opts.max_replays = 400;
    memset(&st, 0, sizeof st);
    TASK_CHECK(af_reduce_case(&c, &opts, &st) == 0);
    TASK_CHECK(st.stopped == AF_REDUCE_EXHAUSTED);
    TASK_CHECK(st.steps >= 3);
    TASK_CHECK(st.replays >= 5);
    TASK_CHECK(st.final.cat == AF_CAT_RET);
    TASK_CHECK(strcmp(st.final.identity, target) == 0);
    TASK_CHECK(tc_file_contains(st.log_path, "REDUCE_COMPLETE"));

    /* The reduced witness still carries the original identity and is
     * strictly smaller (all parameters deleted; one return leaf left). */
    {
        char rcpath[1600];
        af_case rc;
        snprintf(rcpath, sizeof rcpath, "%s/case.abi", out);
        af_case_init(&rc);
        TASK_CHECK(af_case_read(rcpath, &rc) == 0);
        TASK_CHECK(af_case_has_ident(&rc, target));
        TASK_CHECK(rc.nparams == 0);
        TASK_CHECK(rc.nout == 1);
        af_case_free(&rc);
    }

    /* Leave a runnable peer witness package and prove it replays. */
    {
        char peer_dst[1600];
        snprintf(peer_dst, sizeof peer_dst, "%s/fake-peer", out);
        TASK_CHECK(af_copy_file(peer, peer_dst) == 0);
        TASK_CHECK(af_chmod_x(peer_dst) == 0);
        write_fake_replay_script(out, target, "ret");
        char script[1600], slog[1700];
        snprintf(script, sizeof script, "%s/replay-peer.sh", out);
        snprintf(slog, sizeof slog, "%s/script-run.log", rf);
        const char *av[] = { script, NULL };
        TASK_CHECK(af_run_capture(av, out, slog, 15000, &pr) == 0);
        TASK_CHECK(pr.exited && pr.exit_code == 0);
        char prlog[1700];
        snprintf(prlog, sizeof prlog, "%s/peer-replay.log", out);
        TASK_CHECK(tc_file_contains(prlog, "AFDIFF category=ret"));
        {
            char idneedle[200];
            snprintf(idneedle, sizeof idneedle, "id=%s", target);
            TASK_CHECK(tc_file_contains(prlog, idneedle));
        }
    }

    /* Move the whole package to another directory and replay again. */
    snprintf(moved, sizeof moved, "%s/moved-package", dir);
    TASK_CHECK(af_copy_tree(out, moved) == 0);
    snprintf(movedscript, sizeof movedscript, "%s/replay-peer.sh", moved);
    snprintf(movedlog, sizeof movedlog, "%s/moved-script.log", dir);
    const char *av2[] = { movedscript, NULL };
    TASK_CHECK(af_run_capture(av2, moved, movedlog, 15000, &pr) == 0);
    TASK_CHECK(pr.exited && pr.exit_code == 0);
    snprintf(movedlog, sizeof movedlog, "%s/peer-replay.log", moved);
    TASK_CHECK(tc_file_contains(movedlog, "AFDIFF category=ret"));

    af_case_free(&c);
    return 0;
}

static int tc_reduce_fake_signal(void)
{
    char dir[1400], rs[1500], out[1600], peer[1600];
    af_case c;
    af_reduce_opts opts;
    af_reduce_stats st;
    struct fake_ctx fx;

    tc_dir("reduce-signal", dir, sizeof dir);
    snprintf(rs, sizeof rs, "%s/witness", dir);
    af_mkdir_p(rs);
    snprintf(out, sizeof out, "%s/reduced", rs);
    TASK_CHECK(build_fake_peer(rs, peer, sizeof peer) == 0);

    af_case_init(&c);
    TASK_CHECK(af_build_fixed(0, &c) == 0);

    memset(&fx, 0, sizeof fx);
    fx.peer = peer;
    fx.mode = "signal";
    fx.sig = SIGSEGV;
    memset(&opts, 0, sizeof opts);
    opts.outdir = out;
    opts.runner = fake_runner;
    opts.user = &fx;
    opts.max_replays = 400;
    memset(&st, 0, sizeof st);
    TASK_CHECK(af_reduce_case(&c, &opts, &st) == 0);
    TASK_CHECK(st.stopped == AF_REDUCE_EXHAUSTED);
    TASK_CHECK(st.steps >= 2);
    TASK_CHECK(st.replays > 1);
    TASK_CHECK(st.final.cat == AF_CAT_SIGNAL);
    TASK_CHECK(st.final.signo == SIGSEGV);
    TASK_CHECK(tc_file_contains(st.log_path, "stopped=0"));

    {
        char rcpath[1600];
        af_case rc;
        snprintf(rcpath, sizeof rcpath, "%s/case.abi", out);
        af_case_init(&rc);
        TASK_CHECK(af_case_read(rcpath, &rc) == 0);
        TASK_CHECK(rc.nparams == 0);
        TASK_CHECK(rc.nout == 1);
        af_case_free(&rc);
    }

    /* Matcher semantics: compile errors/timeouts/other signals and changed
     * identity/direction must never be accepted as the seed failure. */
    {
        af_verdict seed, cand;
        af_verdict_init(&seed);
        seed.cat = AF_CAT_RET; seed.dir = AF_DIR_CALL;
        snprintf(seed.identity, sizeof seed.identity, "%s", c.out[0].ident);
        af_verdict_init(&cand);
        cand.cat = AF_CAT_COMPILE;
        TASK_CHECK(!af_verdict_matches(&seed, &cand, &c));
        af_verdict_init(&cand);
        cand.cat = AF_CAT_TIMEOUT;
        TASK_CHECK(!af_verdict_matches(&seed, &cand, &c));
        af_verdict_init(&cand);
        cand.cat = AF_CAT_RET; cand.dir = AF_DIR_CLOSURE;
        snprintf(cand.identity, sizeof cand.identity, "%s", seed.identity);
        TASK_CHECK(!af_verdict_matches(&seed, &cand, &c));
        af_verdict_init(&cand);
        cand.cat = AF_CAT_RET; cand.dir = AF_DIR_CALL;
        snprintf(cand.identity, sizeof cand.identity, "GONE");
        TASK_CHECK(!af_verdict_matches(&seed, &cand, &c));
        af_verdict_init(&cand);
        cand.cat = AF_CAT_RET; cand.dir = AF_DIR_CALL;
        snprintf(cand.identity, sizeof cand.identity, "%s", c.out[0].ident);
        TASK_CHECK(af_verdict_matches(&seed, &cand, &c));

        af_verdict sigseed, sigcand;
        af_verdict_init(&sigseed);
        sigseed.cat = AF_CAT_SIGNAL; sigseed.signo = SIGSEGV;
        af_verdict_init(&sigcand);
        sigcand.cat = AF_CAT_SIGNAL; sigcand.signo = SIGABRT;
        TASK_CHECK(!af_verdict_matches(&sigseed, &sigcand, &c));
        af_verdict_init(&sigcand);
        sigcand.cat = AF_CAT_SIGNAL; sigcand.signo = SIGSEGV;
        TASK_CHECK(af_verdict_matches(&sigseed, &sigcand, &c));
    }

    af_case_free(&c);
    return 0;
}

static int tc_reduce_ok_case_not_failure(void)
{
    char dir[1400], out[1600], logp[1700], casep[1700];
    af_case c;
    af_reduce_opts opts;
    af_reduce_stats st;
    struct stat stt;
    tc_dir("reduce-ok", dir, sizeof dir);
    snprintf(out, sizeof out, "%s/reduced", dir);
    af_case_init(&c);
    TASK_CHECK(af_build_fixed(2, &c) == 0); /* hfa double2, real oracle */
    memset(&opts, 0, sizeof opts);
    opts.outdir = out;
    opts.runner = NULL; /* default isolated compile+execute oracle */
    memset(&st, 0, sizeof st);
    TASK_CHECK(af_reduce_case(&c, &opts, &st) == 0);
    TASK_CHECK(st.stopped == AF_REDUCE_NO_FAILURE);
    TASK_CHECK(st.replays == 1);
    TASK_CHECK(st.final.cat == AF_CAT_OK);
    snprintf(casep, sizeof casep, "%s/case.abi", out);
    TASK_CHECK(stat(casep, &stt) != 0); /* no reduced witness written */
    snprintf(logp, sizeof logp, "%s/REDUCTION.txt", out);
    TASK_CHECK(tc_file_contains(logp, "no failure on baseline replay"));
    af_case_free(&c);
    return 0;
}

static int tc_reduce_cli_normal(void)
{
    char dir[1400], cp[1500], out[1600], logp[1700];
    af_case c;
    tc_dir("reduce-cli", dir, sizeof dir);
    af_case_init(&c);
    TASK_CHECK(af_build_fixed(1, &c) == 0);
    snprintf(cp, sizeof cp, "%s/case.abi", dir);
    TASK_CHECK(af_case_write(&c, cp) == 0);
    snprintf(out, sizeof out, "%s/reduced", dir);
    char *av[] = { "abi-fuzz", "--reduce", cp, "--out", out, NULL };
    TASK_CHECK(af_cli_main(5, av) == 0);
    snprintf(logp, sizeof logp, "%s/REDUCTION.txt", out);
    TASK_CHECK(tc_file_contains(logp, "stopped=2"));
    TASK_CHECK(tc_file_contains(logp, "REDUCE_COMPLETE"));
    af_case_free(&c);
    return 0;
}

/* ------------------------------------------------------------------ */
/* Task registration (consumed by task_support/driver.c)               */
/* ------------------------------------------------------------------ */

const struct task_case task_cases[] = {
    { "abi_oracle", "fixed_archetypes_layout_and_both_directions",
      tc_oracle_fixed_archetypes },
    { "abi_oracle", "seeded_campaign_all_ok", tc_oracle_seeded_campaign },
    { "abi_oracle", "same_seed_reproduces_cases", tc_oracle_same_seed_repro },
    { "abi_oracle", "directory_migration_replay", tc_oracle_migration_replay },
    { "abi_oracle", "normal_cases_not_failures", tc_oracle_normal_not_failure },
    { "abi_oracle", "upstream_aggregate_regression_controls",
      tc_oracle_upstream_controls },

    { "abi_replay", "case_save_load_roundtrip", tc_replay_save_load },
    { "abi_replay", "codegen_deterministic_from_case",
      tc_replay_codegen_deterministic },
    { "abi_replay", "cli_replay_file_directory_and_errors",
      tc_replay_cli_modes },
    { "abi_replay", "finding_package_replay_survives_move",
      tc_replay_finding_package },

    { "abi_reduce", "test_peer_field_error_reduced_witness",
      tc_reduce_fake_field },
    { "abi_reduce", "test_peer_signal_reduced_witness",
      tc_reduce_fake_signal },
    { "abi_reduce", "ok_case_is_not_reduced_as_failure",
      tc_reduce_ok_case_not_failure },
    { "abi_reduce", "cli_reduce_normal_case", tc_reduce_cli_normal },
};

const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
