/*
 * cli.c - command line entry logic for the abi-fuzz toolkit.
 *
 * Modes:
 *   abi-fuzz --seed N --cases N --out DIR
 *       Generate a deterministic campaign (fixed archetypes first, then
 *       seeded random cases), run every case in an isolated compile+execute
 *       pipeline and write cases/ plus findings/ under DIR.
 *   abi-fuzz --replay CASE
 *       Replay a case.abi file (or a directory containing one) by
 *       regenerating sources and running the oracle.  Exit 0 when the
 *       case verifies, 1 when a failure category is reproduced, 2 on
 *       usage/load/harness errors.
 *   abi-fuzz --reduce CASE --out DIR
 *       Load a witness case, run the deterministic reducer and write the
 *       reduced case, REDUCTION.txt and a replayable witness package.
 */
#include "abi_fuzz.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/types.h>

static void usage(FILE *out)
{
    fprintf(out,
        "usage:\n"
        "  abi-fuzz --seed N --cases N --out DIR\n"
        "  abi-fuzz --replay CASE [--out DIR]\n"
        "  abi-fuzz --reduce CASE --out DIR\n"
        "  abi-fuzz --help\n\n"
        "CASE is a case.abi file or a witness/case directory.\n"
        "See testsuite/abi-fuzz/README.md for the case format and scope.\n");
}

static const char *opt_value(int argc, char **argv, int *i,
                              const char *longopt)
{
    const char *a = argv[*i];
    size_t l = strlen(longopt);
    if (!strncmp(a, longopt, l) && a[l] == '=') return a + l + 1;
    if (!strcmp(a, longopt)) {
        if (*i + 1 >= argc) {
            fprintf(stderr, "abi-fuzz: option %s requires a value\n", longopt);
            return NULL;
        }
        ++*i;
        return argv[*i];
    }
    return NULL; /* option not present at this position */
}

/* Resolve a CASE argument to a case.abi path (accepts a directory). */
static int resolve_case_path(const char *casearg, char *out, size_t cap)
{
    struct stat st;
    if (stat(casearg, &st) != 0) {
        snprintf(out, cap, "%s", casearg);
        return 0; /* let af_case_read report the open failure */
    }
    if (S_ISDIR(st.st_mode)) {
        snprintf(out, cap, "%s/case.abi", casearg);
        return 0;
    }
    snprintf(out, cap, "%s", casearg);
    return 0;
}

static void dir_of_path(const char *path, char *out, size_t cap)
{
    const char *slash = strrchr(path, '/');
    if (!slash) snprintf(out, cap, ".");
    else if (slash == path) snprintf(out, cap, "/");
    else {
        size_t n = (size_t)(slash - path);
        if (n >= cap) n = cap - 1;
        memcpy(out, path, n);
        out[n] = 0;
    }
}

static int cmd_replay(const char *casearg)
{
    char casepath[1400], casedir[1300], workdir[1400];
    af_case c;
    af_oracle_result res;
    int rc;

    resolve_case_path(casearg, casepath, sizeof casepath);
    af_case_init(&c);
    if (af_case_read(casepath, &c) != 0) {
        fprintf(stderr, "abi-fuzz: cannot read case file: %s\n", casepath);
        af_case_free(&c);
        return 2;
    }
    dir_of_path(casepath, casedir, sizeof casedir);
    snprintf(workdir, sizeof workdir, "%s/replay-work", casedir);
    if (af_mkdir_p(workdir) != 0) {
        const char *tmp = getenv("TMPDIR");
        snprintf(workdir, sizeof workdir, "%s/abi-replay-%ld",
                 tmp && *tmp ? tmp : "/tmp", (long)getpid());
        if (af_mkdir_p(workdir) != 0) {
            fprintf(stderr, "abi-fuzz: cannot create replay work dir\n");
            af_case_free(&c);
            return 2;
        }
    }

    memset(&res, 0, sizeof res);
    rc = af_oracle_run(&c, workdir, &res);
    if (rc != 0) {
        fprintf(stderr, "abi-fuzz: oracle pipeline failed\n");
        af_oracle_result_free(&res);
        af_case_free(&c);
        return 2;
    }
    if (res.report) fputs(res.report, stdout);
    printf("REPLAY_VERDICT case=%s category=%s direction=%s signo=%d "
           "identity=%s path=%s checks=%u call=%d closure=%d\n",
           c.caseid, af_cat_name(res.v.cat), af_dir_name(res.v.dir),
           res.v.signo,
           res.v.identity[0] ? res.v.identity : "-",
           res.v.path[0] ? res.v.path : "-",
           res.leaf_checks, res.call_ran, res.closure_ran);
    int verdict_rc = (res.v.cat == AF_CAT_OK) ? 0 : 1;
    af_oracle_result_free(&res);
    af_case_free(&c);
    return verdict_rc;
}

static int cmd_reduce(const char *casearg, const char *outdir)
{
    char casepath[1400];
    af_case c;
    af_reduce_opts opts;
    af_reduce_stats st;

    if (!outdir || !*outdir) {
        fprintf(stderr, "abi-fuzz: --reduce requires --out DIR\n");
        return 2;
    }
    resolve_case_path(casearg, casepath, sizeof casepath);
    af_case_init(&c);
    if (af_case_read(casepath, &c) != 0) {
        fprintf(stderr, "abi-fuzz: cannot read case file: %s\n", casepath);
        af_case_free(&c);
        return 2;
    }
    if (af_mkdir_p(outdir) != 0) {
        fprintf(stderr, "abi-fuzz: cannot create out dir: %s\n", outdir);
        af_case_free(&c);
        return 2;
    }
    memset(&opts, 0, sizeof opts);
    opts.outdir = outdir;
    opts.runner = NULL; /* isolated compile+execute oracle per candidate */
    if (af_reduce_case(&c, &opts, &st) != 0) {
        fprintf(stderr, "abi-fuzz: reduction failed\n");
        af_case_free(&c);
        return 2;
    }
    printf("REDUCE_RESULT stopped=%d steps=%u replays=%u category=%s "
           "direction=%s identity=%s\n",
           st.stopped, st.steps, st.replays, af_cat_name(st.final.cat),
           af_dir_name(st.final.dir),
           st.final.identity[0] ? st.final.identity : "-");
    printf("REDUCE_LOG %s\n", st.log_path);

    if (st.stopped == AF_REDUCE_NO_FAILURE) {
        printf("REDUCE_NO_FAILURE baseline case verifies OK\n");
        af_case_free(&c);
        return 0;
    }

    /* Final confirmation run of the reduced case, then a package with
     * sources and a movable replay.sh. */
    {
        char reduced[1400], frdir[1400], pkgdir[1400];
        af_case fc;
        af_oracle_result fr;
        snprintf(reduced, sizeof reduced, "%s/case.abi", outdir);
        af_case_init(&fc);
        if (af_case_read(reduced, &fc) == 0) {
            snprintf(frdir, sizeof frdir, "%s/final-run", outdir);
            memset(&fr, 0, sizeof fr);
            af_oracle_run(&fc, frdir, &fr);
            snprintf(pkgdir, sizeof pkgdir, "%s/witness", outdir);
            af_write_finding_package(&fc, &fr, frdir, pkgdir);
            printf("REDUCE_WITNESS package=%s final_category=%s\n",
                   pkgdir, af_cat_name(fr.v.cat));
            af_oracle_result_free(&fr);
            af_case_free(&fc);
        } else {
            fprintf(stderr, "abi-fuzz: reduced case missing\n");
        }
    }
    af_case_free(&c);
    return 0;
}

static int cmd_campaign(uint64_t seed, size_t cases, const char *outdir)
{
    af_campaign_summary sum;
    int rc;
    if (!outdir || !*outdir) {
        usage(stderr);
        return 2;
    }
    rc = af_campaign_run(seed, cases, outdir, &sum);
    if (rc != 0) {
        fprintf(stderr, "abi-fuzz: campaign failed\n");
        return 1;
    }
    printf("ABI_FUZZ_CAMPAIGN_DONE out=%s cases=%zu ok=%zu findings=%zu\n",
           outdir, sum.cases, sum.ok, sum.findings);
    /* A completed campaign is a successful tool run; findings are saved
     * as packages under out/findings and can be replayed/reduced. */
    return 0;
}

int af_cli_main(int argc, char **argv)
{
    const char *seed_s = NULL, *cases_s = NULL, *out = NULL;
    const char *replay_arg = NULL, *reduce_arg = NULL;
    int i;

    for (i = 1; i < argc && argv[i] != NULL; ++i) {
        const char *a = argv[i];
        const char *v;
        if (!strcmp(a, "--help") || !strcmp(a, "-h")) {
            usage(stdout);
            return 0;
        }
        if ((v = opt_value(argc, argv, &i, "--seed")) != NULL) {
            seed_s = v;
        } else if ((v = opt_value(argc, argv, &i, "--cases")) != NULL) {
            cases_s = v;
        } else if ((v = opt_value(argc, argv, &i, "--out")) != NULL) {
            out = v;
        } else if ((v = opt_value(argc, argv, &i, "--replay")) != NULL) {
            replay_arg = v;
        } else if ((v = opt_value(argc, argv, &i, "--reduce")) != NULL) {
            reduce_arg = v;
        } else {
            fprintf(stderr, "abi-fuzz: unknown argument: %s\n", a);
            usage(stderr);
            return 2;
        }
    }

    if (replay_arg) {
        if (out) fprintf(stderr, "abi-fuzz: --out is ignored by --replay\n");
        return cmd_replay(replay_arg);
    }
    if (reduce_arg) {
        return cmd_reduce(reduce_arg, out);
    }
    if (seed_s || cases_s || out) {
        uint64_t seed = seed_s ? strtoull(seed_s, NULL, 10) : 1;
        size_t cases = cases_s ? (size_t)strtoul(cases_s, NULL, 10) : 16;
        if (cases == 0 || cases > 2000) {
            fprintf(stderr, "abi-fuzz: --cases must be in 1..2000\n");
            return 2;
        }
        return cmd_campaign(seed, cases, out);
    }
    usage(stderr);
    return 2;
}
