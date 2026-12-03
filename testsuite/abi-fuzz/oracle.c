/*
 * oracle.c - the isolated ABI oracle pipeline.
 *
 * For each case it:
 *   1. writes case.abi and the generated C sources,
 *   2. compiles them with the system C compiler in a subprocess,
 *   3. runs the generated worker in a fresh subprocess with a timeout,
 *   4. parses the AF report and cross-checks the compiler-exported
 *      sizeof/_Alignof/offsetof facts against libffi's computed layout
 *      using the model tree (the two sides never share offsets),
 *   5. classifies the outcome into the required failure categories.
 *
 * Campaign runs keep per-case directories and leave self-contained
 * finding packages for every non-OK verdict.
 */
#define _POSIX_C_SOURCE 200809L
#include "abi_fuzz.h"

#include <ffi.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <sys/utsname.h>

/* ------------------------------------------------------------------ */
/* Verdict names                                                       */
/* ------------------------------------------------------------------ */

const char *af_cat_name(af_cat cat)
{
    switch (cat) {
    case AF_CAT_OK:        return "ok";
    case AF_CAT_COMPILE:   return "compile";
    case AF_CAT_TOOL:      return "tool";
    case AF_CAT_LAYOUT:    return "layout";
    case AF_CAT_ARG:       return "arg";
    case AF_CAT_RET:       return "ret";
    case AF_CAT_SENTINEL:  return "sentinel";
    case AF_CAT_SIGNAL:    return "signal";
    case AF_CAT_TIMEOUT:   return "timeout";
    }
    return "unknown";
}

af_cat af_cat_parse(const char *s)
{
    if (!s) return AF_CAT_TOOL;
    if (!strcmp(s, "ok")) return AF_CAT_OK;
    if (!strcmp(s, "compile")) return AF_CAT_COMPILE;
    if (!strcmp(s, "tool")) return AF_CAT_TOOL;
    if (!strcmp(s, "layout")) return AF_CAT_LAYOUT;
    if (!strcmp(s, "arg")) return AF_CAT_ARG;
    if (!strcmp(s, "ret")) return AF_CAT_RET;
    if (!strcmp(s, "sentinel")) return AF_CAT_SENTINEL;
    if (!strcmp(s, "signal")) return AF_CAT_SIGNAL;
    if (!strcmp(s, "timeout")) return AF_CAT_TIMEOUT;
    return AF_CAT_TOOL;
}

const char *af_dir_name(af_dir d)
{
    switch (d) {
    case AF_DIR_CALL:     return "call";
    case AF_DIR_CLOSURE:  return "closure";
    default:              return "both";
    }
}

af_dir af_dir_parse(const char *s)
{
    if (!s) return AF_DIR_ANY;
    if (!strcmp(s, "call")) return AF_DIR_CALL;
    if (!strcmp(s, "closure")) return AF_DIR_CLOSURE;
    return AF_DIR_ANY; /* both / direct */
}

void af_verdict_init(af_verdict *v)
{
    memset(v, 0, sizeof *v);
    v->cat = AF_CAT_OK;
    v->dir = AF_DIR_ANY;
    v->signo = 0;
}

int af_verdict_matches(const af_verdict *seed, const af_verdict *cand,
                       const af_case *cand_case)
{
    if (seed->cat != cand->cat) return 0;
    if (seed->dir != AF_DIR_ANY && cand->dir != AF_DIR_ANY &&
        seed->dir != cand->dir)
        return 0;
    if (seed->cat == AF_CAT_SIGNAL && seed->signo != cand->signo)
        return 0;
    if (seed->cat == AF_CAT_ARG || seed->cat == AF_CAT_RET) {
        /* Leaf diffs must keep the exact stable leaf identity, and the
         * leaf declaration/occurrence must still exist in the candidate. */
        if (seed->identity[0] == 0 ||
            strcmp(seed->identity, cand->identity) != 0)
            return 0;
        if (!af_case_has_ident(cand_case, seed->identity))
            return 0;
    } else if (seed->cat == AF_CAT_SENTINEL) {
        /* Sentinel corruption is tied to a generated guard slot id. */
        if (seed->identity[0] == 0 ||
            strcmp(seed->identity, cand->identity) != 0)
            return 0;
        if (!af_case_guard_present(cand_case, seed->identity))
            return 0;
    }
    return 1;
}

/* ------------------------------------------------------------------ */
/* Report parsing                                                      */
/* ------------------------------------------------------------------ */

typedef struct { char id[AF_ID_LEN]; size_t size, align; } nl_ent;
typedef struct { char key[AF_KEY_LEN]; size_t off; } no_ent;
typedef struct { char id[AF_ID_LEN]; size_t size, align; } fl_ent;
typedef struct { char id[AF_ID_LEN]; unsigned idx; size_t off; } fo_ent;

typedef struct {
    nl_ent *nl; size_t nnl, cnl;
    no_ent *no; size_t nno, cno;
    fl_ent *fl; size_t nfl, cfl;
    fo_ent *fo; size_t nfo, cfo;
    af_verdict first;
    int have_first;
    int call_ok, clo_ok;
    unsigned done_checks;
} report;

static void rep_push_nl(report *r, const char *id, size_t sz, size_t al)
{
    if (r->nnl == r->cnl) { r->cnl = r->cnl ? r->cnl * 2 : 64;
        r->nl = realloc(r->nl, r->cnl * sizeof *r->nl); }
    snprintf(r->nl[r->nnl].id, sizeof r->nl[0].id, "%s", id);
    r->nl[r->nnl].size = sz; r->nl[r->nnl].align = al; ++r->nnl;
}
static void rep_push_no(report *r, const char *key, size_t off)
{
    if (r->nno == r->cno) { r->cno = r->cno ? r->cno * 2 : 256;
        r->no = realloc(r->no, r->cno * sizeof *r->no); }
    snprintf(r->no[r->nno].key, sizeof r->no[0].key, "%s", key);
    r->no[r->nno].off = off; ++r->nno;
}
static void rep_push_fl(report *r, const char *id, size_t sz, size_t al)
{
    if (r->nfl == r->cfl) { r->cfl = r->cfl ? r->cfl * 2 : 64;
        r->fl = realloc(r->fl, r->cfl * sizeof *r->fl); }
    snprintf(r->fl[r->nfl].id, sizeof r->fl[0].id, "%s", id);
    r->fl[r->nfl].size = sz; r->fl[r->nfl].align = al; ++r->nfl;
}
static void rep_push_fo(report *r, const char *id, unsigned idx, size_t off)
{
    if (r->nfo == r->cfo) { r->cfo = r->cfo ? r->cfo * 2 : 256;
        r->fo = realloc(r->fo, r->cfo * sizeof *r->fo); }
    snprintf(r->fo[r->nfo].id, sizeof r->fo[0].id, "%s", id);
    r->fo[r->nfo].idx = idx; r->fo[r->nfo].off = off; ++r->nfo;
}

static const nl_ent *find_nl(const report *r, const char *id)
{ size_t i; for (i=0;i<r->nnl;++i) if (!strcmp(r->nl[i].id,id)) return &r->nl[i]; return NULL; }
static const fl_ent *find_fl(const report *r, const char *id)
{ size_t i; for (i=0;i<r->nfl;++i) if (!strcmp(r->fl[i].id,id)) return &r->fl[i]; return NULL; }
static const no_ent *find_no(const report *r, const char *key)
{ size_t i; for (i=0;i<r->nno;++i) if (!strcmp(r->no[i].key,key)) return &r->no[i]; return NULL; }
static const fo_ent *find_fo(const report *r, const char *id, unsigned idx)
{ size_t i; for (i=0;i<r->nfo;++i) if (!strcmp(r->fo[i].id,id)&&r->fo[i].idx==idx) return &r->fo[i]; return NULL; }

static void parse_diff_line(const char *line, report *r)
{
    char buf[2048];
    char *tok, *save = NULL;
    af_verdict v;
    af_verdict_init(&v);
    snprintf(buf, sizeof buf, "%s", line);
    tok = strtok_r(buf, " \t\r\n", &save);
    if (!tok || strcmp(tok, "AFDIFF")) return;
    while ((tok = strtok_r(NULL, " \t\r\n", &save)) != NULL) {
        char *eq = strchr(tok, '=');
        if (!eq) continue;
        *eq = 0;
        const char *k = tok, *val = eq + 1;
        if (!strcmp(k, "category")) v.cat = af_cat_parse(val);
        else if (!strcmp(k, "dir")) v.dir = af_dir_parse(val);
        else if (!strcmp(k, "id")) snprintf(v.identity, sizeof v.identity, "%s", val);
        else if (!strcmp(k, "path")) snprintf(v.path, sizeof v.path, "%s", val);
        else if (!strcmp(k, "want")) snprintf(v.want, sizeof v.want, "%s", val);
        else if (!strcmp(k, "got")) snprintf(v.got, sizeof v.got, "%s", val);
    }
    if (!r->have_first) { r->first = v; r->have_first = 1; }
}

static void parse_report_text(const char *text, report *r)
{
    char *dup, *line, *save = NULL;
    if (!text) return;
    dup = strdup(text);
    if (!dup) return;
    line = strtok_r(dup, "\n", &save);
    while (line) {
        char tag[32];
        if (sscanf(line, "%31s", tag) == 1) {
            if (!strcmp(tag, "NL")) {
                char id[AF_ID_LEN]; size_t sz, al;
                if (sscanf(line, "NL %23s %zu %zu", id, &sz, &al) == 3)
                    rep_push_nl(r, id, sz, al);
            } else if (!strcmp(tag, "NO")) {
                char key[AF_KEY_LEN]; size_t off;
                if (sscanf(line, "NO %319s %zu", key, &off) == 2)
                    rep_push_no(r, key, off);
            } else if (!strcmp(tag, "FL")) {
                char id[AF_ID_LEN]; size_t sz, al;
                if (sscanf(line, "FL %23s %zu %zu", id, &sz, &al) == 3)
                    rep_push_fl(r, id, sz, al);
            } else if (!strcmp(tag, "FO")) {
                char id[AF_ID_LEN]; unsigned idx; size_t off;
                if (sscanf(line, "FO %23s %u %zu", id, &idx, &off) == 3)
                    rep_push_fo(r, id, idx, off);
            } else if (!strcmp(tag, "AFDIFF")) {
                parse_diff_line(line, r);
            } else if (!strcmp(tag, "AFOKDIR")) {
                char d[16]; unsigned c;
                if (sscanf(line, "AFOKDIR dir=%15s checks=%u", d, &c) == 2) {
                    if (!strcmp(d, "call")) r->call_ok = 1;
                    if (!strcmp(d, "closure")) r->clo_ok = 1;
                }
            } else if (!strcmp(tag, "AFDONE")) {
                unsigned c;
                if (sscanf(line, "AFDONE checks=%u", &c) == 1) r->done_checks = c;
            }
        }
        line = strtok_r(NULL, "\n", &save);
    }
    free(dup);
}

/* ------------------------------------------------------------------ */
/* Independent layout cross-check (compiler facts vs libffi facts)     */
/* ------------------------------------------------------------------ */

static int layout_walk(const af_node *s, size_t base, const char *kp,
                       const report *r, af_verdict *v)
{
    const nl_ent *nl = find_nl(r, s->id);
    const fl_ent *fl = find_fl(r, s->id);
    if (!nl || !fl) {
        v->cat = AF_CAT_LAYOUT; v->dir = AF_DIR_ANY;
        snprintf(v->identity, sizeof v->identity, "%s", s->id);
        snprintf(v->path, sizeof v->path, "%s/%s missing layout evidence "
                 "(native=%d ffi=%d)", kp, s->id, !!nl, !!fl);
        return 1;
    }
    if (nl->size != fl->size || nl->align != fl->align) {
        v->cat = AF_CAT_LAYOUT; v->dir = AF_DIR_ANY;
        snprintf(v->identity, sizeof v->identity, "%s", s->id);
        snprintf(v->path, sizeof v->path, "%s/%s sizeof/align", kp, s->id);
        snprintf(v->want, sizeof v->want, "size=%zu align=%zu", nl->size, nl->align);
        snprintf(v->got, sizeof v->got, "size=%zu align=%zu", fl->size, fl->align);
        snprintf(v->detail, sizeof v->detail,
                 "native compiler layout vs libffi for struct %s", s->id);
        return 1;
    }
    size_t cur = 0;
    size_t j;
    for (j = 0; j < s->nm; ++j) {
        const af_node *m = s->mem[j];
        char key[AF_KEY_LEN];
        snprintf(key, sizeof key, "%s/%s", kp, m->id);
        if (m->nk == AF_N_LEAF) {
            const fo_ent *fo = find_fo(r, s->id, (unsigned)cur);
            const no_ent *no = find_no(r, key);
            size_t foff = fo ? base + fo->off : (size_t)-1;
            size_t noff = no ? no->off : (size_t)-1;
            ++cur;
            if (!fo || !no || foff != noff) {
                v->cat = AF_CAT_LAYOUT; v->dir = AF_DIR_ANY;
                snprintf(v->identity, sizeof v->identity, "%s", m->id);
                snprintf(v->path, sizeof v->path, "%s offset", key);
                snprintf(v->want, sizeof v->want, "native_offset=%zu", noff);
                snprintf(v->got, sizeof v->got, "ffi_offset=%zu", foff);
                return 1;
            }
        } else if (m->nk == AF_N_STRUCT) {
            const fo_ent *fo = find_fo(r, s->id, (unsigned)cur);
            if (!fo) {
                v->cat = AF_CAT_LAYOUT; v->dir = AF_DIR_ANY;
                snprintf(v->identity, sizeof v->identity, "%s", m->id);
                snprintf(v->path, sizeof v->path, "%s missing FO entry", key);
                return 1;
            }
            size_t start = base + fo->off;
            ++cur;
            if (layout_walk(m, start, key, r, v)) return 1;
        } else if (m->nk == AF_N_ARRAY) {
            size_t i;
            for (i = 0; i < m->len; ++i) {
                const fo_ent *fo = find_fo(r, s->id, (unsigned)(cur + i));
                char kseg[AF_KEY_LEN];
                snprintf(kseg, sizeof kseg, "%s[%zu]", key, i);
                size_t slot = fo ? base + fo->off : (size_t)-1;
                if (m->elem->nk == AF_N_LEAF) {
                    char lkey[AF_KEY_LEN];
                    const no_ent *no;
                    snprintf(lkey, sizeof lkey, "%s/%s", kseg, m->elem->id);
                    no = find_no(r, lkey);
                    size_t noff = no ? no->off : (size_t)-1;
                    if (!fo || !no || slot != noff) {
                        v->cat = AF_CAT_LAYOUT; v->dir = AF_DIR_ANY;
                        snprintf(v->identity, sizeof v->identity, "%s", m->elem->id);
                        snprintf(v->path, sizeof v->path, "%s offset", lkey);
                        snprintf(v->want, sizeof v->want, "native_offset=%zu", noff);
                        snprintf(v->got, sizeof v->got, "ffi_offset=%zu", slot);
                        return 1;
                    }
                } else if (m->elem->nk == AF_N_STRUCT) {
                    char epfx[AF_KEY_LEN];
                    snprintf(epfx, sizeof epfx, "%s/%s", kseg, m->elem->id);
                    if (!fo) {
                        v->cat = AF_CAT_LAYOUT; v->dir = AF_DIR_ANY;
                        snprintf(v->identity, sizeof v->identity, "%s", m->elem->id);
                        snprintf(v->path, sizeof v->path, "%s missing FO", epfx);
                        return 1;
                    }
                    if (layout_walk(m->elem, slot, epfx, r, v)) return 1;
                }
            }
            cur += m->len;
        }
    }
    return 0;
}

static int check_layout_all(const af_case *c, const report *r, af_verdict *v)
{
    size_t i;
    if (r->nnl == 0 || r->nfl == 0) return 0; /* peer without layout evidence */
    for (i = 0; i < c->nparams; ++i) {
        const af_node *t = c->params[i].type;
        char kp[AF_KEY_LEN];
        if (t->nk != AF_N_STRUCT) continue;
        snprintf(kp, sizeof kp, "%s/%s", c->params[i].id, t->id);
        if (layout_walk(t, 0, kp, r, v)) return 1;
    }
    if (c->ret && c->ret->nk == AF_N_STRUCT) {
        char kp[AF_KEY_LEN];
        snprintf(kp, sizeof kp, "RET/%s", c->ret->id);
        if (layout_walk(c->ret, 0, kp, r, v)) return 1;
    }
    return 0;
}

/* ------------------------------------------------------------------ */
/* Classification                                                      */
/* ------------------------------------------------------------------ */

void af_classify_report(const af_case *c, const char *logtext,
                        const af_proc_result *pr, af_verdict *v)
{
    report r;
    memset(&r, 0, sizeof r);
    af_verdict_init(v);

    if (pr) {
        if (pr->timed_out) {
            v->cat = AF_CAT_TIMEOUT;
            snprintf(v->detail, sizeof v->detail,
                     "subprocess timed out (exit status=%d)", pr->exit_code);
            free(r.nl); free(r.no); free(r.fl); free(r.fo);
            return;
        }
        if (pr->signaled) {
            v->cat = AF_CAT_SIGNAL;
            v->signo = pr->signo;
            v->dir = AF_DIR_ANY;
            snprintf(v->path, sizeof v->path, "worker killed by signal %d",
                     pr->signo);
            snprintf(v->detail, sizeof v->detail,
                     "WIFSIGNALED WTERMSIG=%d", pr->signo);
            parse_report_text(logtext, &r);
            if (r.have_first)
                snprintf(v->identity, sizeof v->identity, "%s", r.first.identity);
            free(r.nl); free(r.no); free(r.fl); free(r.fo);
            return;
        }
    }

    parse_report_text(logtext, &r);

    af_verdict lv;
    af_verdict_init(&lv);
    if (check_layout_all(c, &r, &lv)) {
        *v = lv;
        free(r.nl); free(r.no); free(r.fl); free(r.fo);
        return;
    }

    if (r.have_first) {
        *v = r.first;
        if (v->cat == AF_CAT_OK) v->cat = AF_CAT_TOOL;
        if (!v->detail[0])
            snprintf(v->detail, sizeof v->detail,
                      "first AFDIFF in worker report");
        free(r.nl); free(r.no); free(r.fl); free(r.fo);
        return;
    }

    if (pr && pr->spawn_failed) {
        v->cat = AF_CAT_TOOL;
        snprintf(v->detail, sizeof v->detail, "failed to spawn worker");
    } else if (pr && !pr->exited) {
        v->cat = AF_CAT_TOOL;
        snprintf(v->detail, sizeof v->detail, "worker did not exit");
    } else if (pr && pr->exit_code != 0) {
        v->cat = AF_CAT_TOOL;
        snprintf(v->detail, sizeof v->detail,
                 "worker exited with status %d and no AFDIFF report",
                 pr->exit_code);
    } else {
        v->cat = AF_CAT_OK;
    }
    free(r.nl); free(r.no); free(r.fl); free(r.fo);
}

/* ------------------------------------------------------------------ */
/* Toolchain / meta                                                    */
/* ------------------------------------------------------------------ */

static void write_meta(const af_case *c, const char *dir)
{
    char path[1200], machine[256] = "unknown", version[512] = "unknown";
    const char *cc = af_cc();
    af_proc_result pr;
    char *log = NULL;
    size_t len = 0;
    FILE *f;
    time_t now = time(NULL);
    struct utsname u;

    snprintf(path, sizeof path, "%s/cc-machine.log", dir);
    const char *argv_m[] = { cc, "-dumpmachine", NULL };
    if (af_run_capture(argv_m, dir, path, 10000, &pr) == 0 && pr.exited &&
        pr.exit_code == 0 && af_file_read(path, &log, &len) == 0) {
        char *nl = strpbrk(log, "\r\n");
        if (nl) *nl = 0;
        snprintf(machine, sizeof machine, "%s", log);
        free(log); log = NULL;
    }
    snprintf(path, sizeof path, "%s/cc-version.log", dir);
    const char *argv_v[] = { cc, "--version", NULL };
    if (af_run_capture(argv_v, dir, path, 10000, &pr) == 0 && pr.exited &&
        pr.exit_code == 0 && af_file_read(path, &log, &len) == 0) {
        char *nl = strpbrk(log, "\r\n");
        if (nl) *nl = 0;
        snprintf(version, sizeof version, "%s", log);
        free(log);
    }
    snprintf(path, sizeof path, "%s/meta.txt", dir);
    f = fopen(path, "wb");
    if (!f) return;
    if (uname(&u) == 0)
        fprintf(f, "platform=%s %s %s\n", u.sysname, u.release, u.machine);
    fprintf(f, "host_triplet=%s\n", machine);
    fprintf(f, "compiler=%s\n", version);
    fprintf(f, "cc=%s\n", cc);
    fprintf(f, "libffi_version=%s\n", FFI_VERSION_STRING);
    fprintf(f, "ffi_abi=FFI_DEFAULT_ABI(%d)\n", (int)FFI_DEFAULT_ABI);
    fprintf(f, "ffi_include=%s\n", af_ffi_include_dir());
    fprintf(f, "ffi_lib=%s\n", af_ffi_lib());
    fprintf(f, "repo_root=%s\n", af_repo_root());
    fprintf(f, "caseid=%s\n", c->caseid);
    fprintf(f, "seed=%llu\n", (unsigned long long)c->seed);
    fprintf(f, "archetype=%s\n", c->archetype[0] ? c->archetype : "-");
    fprintf(f, "generated_utc=%s", ctime(&now));
    fclose(f);
}

/* ------------------------------------------------------------------ */
/* Oracle run                                                          */
/* ------------------------------------------------------------------ */

void af_oracle_result_free(af_oracle_result *r)
{
    if (!r) return;
    free(r->report);
    r->report = NULL;
}

int af_oracle_run(const af_case *c, const char *dir, af_oracle_result *res)
{
    char dabs[1400];
    char cpath[1400], npath[1400], wpath[1400], opath[1400], lpath[1400];
    const char *cc = af_cc();
    const char *ffiinc = af_ffi_include_dir();
    const char *ffilib = af_ffi_lib();
    af_proc_result pr;
    char *log = NULL;
    size_t len = 0;
    const char *cargv[16];
    const char *wargv[2];

    memset(res, 0, sizeof *res);
    af_verdict_init(&res->v);
    if (af_mkdir_p(dir) != 0) {
        res->v.cat = AF_CAT_TOOL;
        snprintf(res->v.detail, sizeof res->v.detail, "cannot create %s", dir);
        return 0;
    }
    /* All artifact paths and the log paths are absolute so the child
     * processes can run with their inherited working directory. */
    if (!realpath(dir, dabs)) snprintf(dabs, sizeof dabs, "%s", dir);
    snprintf(res->dir, sizeof res->dir, "%s", dabs);

    snprintf(cpath, sizeof cpath, "%s/case.abi", dabs);
    if (af_case_write(c, cpath) != 0) {
        res->v.cat = AF_CAT_TOOL;
        snprintf(res->v.detail, sizeof res->v.detail, "case write failed");
        return 0;
    }
    if (af_gen_sources(c, dabs) != 0) {
        res->v.cat = AF_CAT_TOOL;
        snprintf(res->v.detail, sizeof res->v.detail, "source generation failed");
        return 0;
    }
    write_meta(c, dabs);

    snprintf(npath, sizeof npath, "%s/af_native.c", dabs);
    snprintf(wpath, sizeof wpath, "%s/af_worker.c", dabs);
    snprintf(opath, sizeof opath, "%s/worker", dabs);
    snprintf(lpath, sizeof lpath, "%s/compile.log", dabs);
    cargv[0] = cc;
    cargv[1] = "-std=c11";
    cargv[2] = "-O1";
    cargv[3] = "-g";
    cargv[4] = "-I";
    cargv[5] = ffiinc;
    cargv[6] = npath;
    cargv[7] = wpath;
    cargv[8] = ffilib;
    cargv[9] = "-o";
    cargv[10] = opath;
    cargv[11] = NULL;

    if (af_run_capture(cargv, NULL, lpath, 180000, &pr) != 0 || pr.spawn_failed) {
        res->v.cat = AF_CAT_COMPILE;
        snprintf(res->v.detail, sizeof res->v.detail,
                 "compiler could not be spawned (%s)", cc);
        return 0;
    }
    if (pr.timed_out) {
        res->v.cat = AF_CAT_TIMEOUT;
        snprintf(res->v.detail, sizeof res->v.detail, "compile timed out");
        return 0;
    }
    if (!pr.exited || pr.exit_code != 0) {
        res->v.cat = AF_CAT_COMPILE;
        res->v.dir = AF_DIR_ANY;
        if (af_file_read(lpath, &log, &len) == 0 && log) {
            const char *tail = log;
            if (len > 600) tail = log + len - 600;
            snprintf(res->v.detail, sizeof res->v.detail,
                     "compiler exit=%d: %.500s", pr.exit_code, tail);
            free(log);
        } else {
            snprintf(res->v.detail, sizeof res->v.detail,
                     "compiler exit=%d", pr.exit_code);
        }
        snprintf(res->v.path, sizeof res->v.path, "compile");
        return 0;
    }

    snprintf(lpath, sizeof lpath, "%s/run.log", dabs);
    wargv[0] = opath;
    wargv[1] = NULL;
    if (af_run_capture(wargv, NULL, lpath, 45000, &pr) != 0 || pr.spawn_failed) {
        res->v.cat = AF_CAT_TOOL;
        snprintf(res->v.detail, sizeof res->v.detail, "worker could not be spawned");
        return 0;
    }
    if (af_file_read(lpath, &log, &len) == 0) res->report = log;
    else res->report = NULL;

    af_classify_report(c, res->report ? res->report : "", &pr, &res->v);

    /* Derive run flags/counts from the report for the result summary. */
    if (res->report) {
        if (strstr(res->report, "AFOKDIR dir=call")) res->call_ran = 1;
        if (strstr(res->report, "AFOKDIR dir=closure")) res->closure_ran = 1;
        const char *p = strstr(res->report, "AFDONE checks=");
        if (p) sscanf(p, "AFDONE checks=%u", &res->leaf_checks);
        res->layout_ok = (res->v.cat != AF_CAT_LAYOUT);
    }
    return 0;
}

int af_default_reduce_runner(const af_case *c, const char *workdir,
                             void *user, af_verdict *v)
{
    af_oracle_result res;
    (void)user;
    memset(&res, 0, sizeof res);
    if (af_oracle_run(c, workdir, &res) != 0) {
        af_verdict_init(v);
        v->cat = AF_CAT_TOOL;
        snprintf(v->detail, sizeof v->detail, "oracle pipeline returned error");
        return 0;
    }
    *v = res.v;
    af_oracle_result_free(&res);
    return 0;
}

/* ------------------------------------------------------------------ */
/* Finding package                                                     */
/* ------------------------------------------------------------------ */

static void write_replay_sh(const char *pkgdir, const af_case *c)
{
    char path[1300];
    FILE *f;
    (void)c;
    snprintf(path, sizeof path, "%s/replay.sh", pkgdir);
    f = fopen(path, "wb");
    if (!f) return;
    fprintf(f, "#!/bin/sh\n");
    fprintf(f, "# Auto-generated ABI fuzz replay witness: %s\n", c->caseid);
    fprintf(f, "# Self-contained package: move this directory anywhere and\n");
    fprintf(f, "# run ./replay.sh.  It replays case.abi through the\n");
    fprintf(f, "# abi-fuzz tool (deterministic regeneration, no RNG).\n");
    fprintf(f, "set -eu\n");
    fprintf(f, "HERE=$(CDPATH= cd -- \"$(dirname -- \"$0\")\" && pwd)\n");
    fprintf(f, "AF_FUZZ_TOOL=\"%s/.task-build/abi-fuzz\"\n", af_repo_root());
    fprintf(f, "if [ -x \"$AF_FUZZ_TOOL\" ]; then\n");
    fprintf(f, "  exec \"$AF_FUZZ_TOOL\" --replay \"$HERE/case.abi\"\n");
    fprintf(f, "fi\n");
    fprintf(f, "CC=\"${CC:-cc}\"\n");
    fprintf(f, "ROOT=\"%s\"\n", af_repo_root());
    fprintf(f, "\"$CC\" -std=c11 -O1 -g "
            "-I\"$ROOT/.task-build/ffi/include\" \\\n");
    fprintf(f, "  \"$HERE/af_native.c\" \"$HERE/af_worker.c\" "
            "\"$ROOT/.task-build/ffi/.libs/libffi.a\" \\\n");
    fprintf(f, "  -o \"$HERE/replay-worker\"\n");
    fprintf(f, "\"$HERE/replay-worker\" > \"$HERE/replay-run.log\" 2>&1 || true\n");
    fprintf(f, "cat \"$HERE/replay-run.log\"\n");
    fprintf(f, "if grep -q '^AFDIFF' \"$HERE/replay-run.log\"; then exit 1; fi\n");
    fclose(f);
    af_chmod_x(path);
}

int af_write_finding_package(const af_case *c, const af_oracle_result *r,
                             const char *case_dir, const char *pkgdir)
{
    static const char *files[] = {
        "case.abi", "af_types.h", "af_native.c", "af_worker.c",
        "compile.log", "run.log", "meta.txt",
        "cc-machine.log", "cc-version.log", NULL
    };
    char src[1300], dst[1300], diff[1300];
    FILE *f;
    size_t i;
    if (af_mkdir_p(pkgdir) != 0) return -1;
    for (i = 0; files[i]; ++i) {
        snprintf(src, sizeof src, "%s/%s", case_dir, files[i]);
        snprintf(dst, sizeof dst, "%s/%s", pkgdir,
                 !strcmp(files[i], "run.log") ? "report.log" : files[i]);
        if (af_copy_file(src, dst) != 0) {
            /* missing optional log/source is fine for logs; sources matter */
            if (!strcmp(files[i], "af_native.c") ||
                !strcmp(files[i], "af_worker.c") ||
                !strcmp(files[i], "case.abi"))
                return -1;
        }
    }
    snprintf(diff, sizeof diff, "%s/first_diff.txt", pkgdir);
    f = fopen(diff, "wb");
    if (f) {
        const af_verdict *v = &r->v;
        fprintf(f, "caseid=%s\n", c->caseid);
        fprintf(f, "seed=%llu\n", (unsigned long long)c->seed);
        fprintf(f, "archetype=%s\n", c->archetype[0] ? c->archetype : "-");
        fprintf(f, "category=%s\n", af_cat_name(v->cat));
        fprintf(f, "direction=%s\n", af_dir_name(v->dir));
        fprintf(f, "signal=%d\n", v->signo);
        fprintf(f, "identity=%s\n", v->identity[0] ? v->identity : "-");
        fprintf(f, "first_diff_path=%s\n", v->path[0] ? v->path : "-");
        fprintf(f, "want=%s\n", v->want[0] ? v->want : "-");
        fprintf(f, "got=%s\n", v->got[0] ? v->got : "-");
        fprintf(f, "detail=%s\n", v->detail[0] ? v->detail : "-");
        fprintf(f, "toolchain=%s\n", af_cc());
        fprintf(f, "repo_root=%s\n", af_repo_root());
        fclose(f);
    }
    write_replay_sh(pkgdir, c);
    return 0;
}

/* ------------------------------------------------------------------ */
/* Campaign                                                            */
/* ------------------------------------------------------------------ */

int af_campaign_run(uint64_t seed, size_t ncases, const char *outdir,
                    af_campaign_summary *sum)
{
    af_case *cs = NULL;
    size_t n = 0, i;
    char dir[1400], pkg[1400], vpath[1400];
    FILE *vf;
    memset(sum, 0, sizeof *sum);

    if (af_build_campaign(seed, ncases, &cs, &n) != 0) return -1;
    {
        char sub[1400];
        snprintf(sub, sizeof sub, "%s/cases", outdir);
        if (af_mkdir_p(sub) != 0) return -1;
        snprintf(sub, sizeof sub, "%s/findings", outdir);
        if (af_mkdir_p(sub) != 0) return -1;
    }

    for (i = 0; i < n; ++i) {
        af_oracle_result res;
        memset(&res, 0, sizeof res);
        snprintf(dir, sizeof dir, "%s/cases/%03zu-%s", outdir, i + 1,
                 cs[i].caseid);
        if (af_oracle_run(&cs[i], dir, &res) != 0) {
            sum->errors++;
        }
        snprintf(vpath, sizeof vpath, "%s/verdict.txt", dir);
        vf = fopen(vpath, "wb");
        if (vf) {
            fprintf(vf, "category=%s direction=%s signo=%d identity=%s path=%s\n",
                    af_cat_name(res.v.cat), af_dir_name(res.v.dir),
                    res.v.signo,
                    res.v.identity[0] ? res.v.identity : "-",
                    res.v.path[0] ? res.v.path : "-");
            fclose(vf);
        }
        sum->cases++;
        if (res.v.cat == AF_CAT_OK) {
            sum->ok++;
        } else {
            sum->findings++;
            if (res.v.cat == AF_CAT_COMPILE) sum->compile_fail++;
            if (res.v.cat == AF_CAT_TOOL) sum->errors++;
            snprintf(pkg, sizeof pkg, "%s/findings/%03zu-%s-%s-%s",
                     outdir, i + 1, cs[i].caseid,
                     af_dir_name(res.v.dir), af_cat_name(res.v.cat));
            if (af_write_finding_package(&cs[i], &res, dir, pkg) != 0)
                sum->errors++;
        }
        printf("CASE %03zu/%zu %-26s %s", i + 1, n, cs[i].caseid,
               af_cat_name(res.v.cat));
        if (res.v.cat != AF_CAT_OK)
            printf(" dir=%s id=%s %s", af_dir_name(res.v.dir),
                   res.v.identity[0] ? res.v.identity : "-",
                   res.v.path[0] ? res.v.path : "");
        printf("\n");
        fflush(stdout);
        af_oracle_result_free(&res);
        af_case_free(&cs[i]);
    }
    free(cs);

    {
        char spath[1400];
        snprintf(spath, sizeof spath, "%s/summary.txt", outdir);
        vf = fopen(spath, "wb");
        if (vf) {
            fprintf(vf, "CAMPAIGN_SUMMARY seed=%llu cases=%zu ok=%zu "
                    "findings=%zu compile_fail=%zu errors=%zu\n",
                    (unsigned long long)seed, sum->cases, sum->ok,
                    sum->findings, sum->compile_fail, sum->errors);
            fclose(vf);
        }
        printf("CAMPAIGN_SUMMARY seed=%llu cases=%zu ok=%zu findings=%zu "
               "compile_fail=%zu errors=%zu\n",
               (unsigned long long)seed, sum->cases, sum->ok,
               sum->findings, sum->compile_fail, sum->errors);
    }
    return 0;
}
