/*
 * proc.c - subprocess isolation, file and path helpers for abi-fuzz.
 *
 * Every compiler invocation and every generated worker execution goes
 * through af_run_capture(), which fork/execs the command and reaps it
 * with a timeout.  Child output is redirected to a log file so the
 * parent never blocks on pipes.
 */
#define _POSIX_C_SOURCE 200809L
#include "abi_fuzz.h"

#include <errno.h>
#include <dirent.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif

/* ------------------------------------------------------------------ */
/* File helpers                                                        */
/* ------------------------------------------------------------------ */

int af_file_read(const char *path, char **buf, size_t *len)
{
    FILE *f = fopen(path, "rb");
    long sz;
    char *p;
    size_t n;
    if (!f) return -1;
    if (fseek(f, 0, SEEK_END) != 0) { fclose(f); return -1; }
    sz = ftell(f);
    if (sz < 0) { fclose(f); return -1; }
    rewind(f);
    p = (char *)malloc((size_t)sz + 1);
    if (!p) { fclose(f); return -1; }
    n = fread(p, 1, (size_t)sz, f);
    p[n] = 0;
    fclose(f);
    *buf = p;
    if (len) *len = n;
    return 0;
}

int af_file_write(const char *path, const void *data, size_t len)
{
    FILE *f = fopen(path, "wb");
    if (!f) return -1;
    if (len && fwrite(data, 1, len, f) != len) { fclose(f); return -1; }
    if (fclose(f) != 0) return -1;
    return 0;
}

int af_file_write_str(const char *path, const char *s)
{
    return af_file_write(path, s, strlen(s));
}

int af_mkdir_p(const char *path)
{
    char tmp[1100];
    size_t i, n;
    if (!path || !*path) return -1;
    n = strlen(path);
    if (n >= sizeof(tmp)) return -1;
    memcpy(tmp, path, n + 1);
    /* Create each path component; tolerate existing dirs. */
    for (i = 1; i < n; ++i) {
        if (tmp[i] == '/') {
            tmp[i] = 0;
            if (tmp[0] == 0) continue;
            if (mkdir(tmp, 0755) != 0 && errno != EEXIST) return -1;
            tmp[i] = '/';
        }
    }
    if (mkdir(tmp, 0755) != 0 && errno != EEXIST) return -1;
    return 0;
}

int af_copy_file(const char *src, const char *dst)
{
    FILE *in, *out;
    char buf[8192];
    size_t n;
    in = fopen(src, "rb");
    if (!in) return -1;
    out = fopen(dst, "wb");
    if (!out) { fclose(in); return -1; }
    while ((n = fread(buf, 1, sizeof buf, in)) > 0) {
        if (fwrite(buf, 1, n, out) != n) { fclose(in); fclose(out); return -1; }
    }
    if (ferror(in)) { fclose(in); fclose(out); return -1; }
    fclose(in);
    if (fclose(out) != 0) return -1;
    return 0;
}

int af_chmod_x(const char *path)
{
    struct stat st;
    if (stat(path, &st) != 0) return -1;
    return chmod(path, st.st_mode | S_IXUSR | S_IXGRP | S_IXOTH);
}

/* ------------------------------------------------------------------ */
/* Repository / toolchain location                                     */
/* ------------------------------------------------------------------ */

static char g_root[1024];

/* Walk up from `start` until a directory containing task_support/run.sh
 * is found (the repository root). */
static int find_repo_root(const char *start, char *out, size_t cap)
{
    char cur[1100];
    int depth;
    snprintf(cur, sizeof cur, "%s", start);
    for (depth = 0; depth < 8; ++depth) {
        char marker[1200];
        snprintf(marker, sizeof marker, "%s/task_support/run.sh", cur);
        if (access(marker, F_OK) == 0) {
            snprintf(out, cap, "%s", cur);
            return 0;
        }
        char *slash = strrchr(cur, '/');
        if (!slash || slash == cur) break;
        *slash = 0;
    }
    return -1;
}

const char *af_repo_root(void)
{
    const char *env;
    char exe[1024];
    uint32_t sz = sizeof(exe);
    char real[1024];
    char dir[1024];

    if (g_root[0]) return g_root;
    env = getenv("AF_REPO_ROOT");
    if (env && *env) {
        snprintf(g_root, sizeof g_root, "%s", env);
        return g_root;
    }
#ifdef __APPLE__
    if (_NSGetExecutablePath(exe, &sz) == 0 && realpath(exe, real)) {
        /* Start from the directory containing the executable. */
        snprintf(dir, sizeof dir, "%s", real);
        char *slash = strrchr(dir, '/');
        if (slash && slash != dir) *slash = 0;
        if (find_repo_root(dir, g_root, sizeof g_root) == 0) return g_root;
    }
#endif
    env = getenv("PWD");
    if (env && find_repo_root(env, g_root, sizeof g_root) == 0) return g_root;
    snprintf(g_root, sizeof g_root, "%s", env ? env : ".");
    return g_root;
}

const char *af_cc(void)
{
    const char *cc = getenv("CC");
    return (cc && *cc) ? cc : "cc";
}

const char *af_ffi_include_dir(void)
{
    static char p[1100];
    const char *env = getenv("AF_FFI_INCLUDE");
    if (env && *env) return env;
    snprintf(p, sizeof p, "%s/.task-build/ffi/include", af_repo_root());
    return p;
}

const char *af_ffi_lib(void)
{
    static char p[1100];
    const char *env = getenv("AF_FFI_LIB");
    if (env && *env) return env;
    snprintf(p, sizeof p, "%s/.task-build/ffi/.libs/libffi.a", af_repo_root());
    return p;
}

/* ------------------------------------------------------------------ */
/* Subprocess execution with timeout                                  */
/* ------------------------------------------------------------------ */

int af_run_capture(const char *const argv[], const char *cwd,
                   const char *logpath, int timeout_ms,
                   af_proc_result *res)
{
    pid_t pid;
    int logfd = -1;
    int status;
    int waited;
    struct timespec ts;

    memset(res, 0, sizeof *res);

    if (!argv || !argv[0] || !logpath) return -1;

    logfd = open(logpath, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (logfd < 0) return -1;

    pid = fork();
    if (pid < 0) {
        close(logfd);
        res->spawn_failed = 1;
        return -1;
    }

    if (pid == 0) {
        /* Child: redirect output to the log, optionally chdir, exec. */
        if (cwd && *cwd) {
            if (chdir(cwd) != 0) _exit(127);
        }
        dup2(logfd, STDOUT_FILENO);
        dup2(logfd, STDERR_FILENO);
        if (logfd > STDERR_FILENO) close(logfd);
        execvp(argv[0], (char *const *)argv);
        _exit(127);
    }

    close(logfd);
    logfd = -1;

    waited = 0;
    for (;;) {
        pid_t w = waitpid(pid, &status, WNOHANG);
        if (w == pid) {
            if (WIFEXITED(status)) {
                res->exited = 1;
                res->exit_code = WEXITSTATUS(status);
            } else if (WIFSIGNALED(status)) {
                res->signaled = 1;
                res->signo = WTERMSIG(status);
            }
            return 0;
        }
        if (w < 0) {
            if (errno == EINTR) continue;
            res->spawn_failed = 1;
            return -1;
        }
        if (timeout_ms > 0 && waited >= timeout_ms) {
            kill(pid, SIGKILL);
            waitpid(pid, &status, 0);
            res->timed_out = 1;
            res->signaled = 1;
            res->signo = SIGKILL;
            return 0;
        }
        ts.tv_sec = 0;
        ts.tv_nsec = 20 * 1000 * 1000; /* 20 ms */
        nanosleep(&ts, NULL);
        waited += 20;
    }
}

/* ------------------------------------------------------------------ */
/* Recursive directory copy (regular files only)                       */
/* ------------------------------------------------------------------ */

static int copy_tree_rec(const char *src, const char *dst)
{
    DIR *d;
    struct dirent *de;
    struct stat st;
    char sp[1200], dp[1200];

    if (stat(src, &st) != 0) return -1;
    if (S_ISDIR(st.st_mode)) {
        if (af_mkdir_p(dst) != 0) return -1;
        d = opendir(src);
        if (!d) return -1;
        while ((de = readdir(d)) != NULL) {
            if (!strcmp(de->d_name, ".") || !strcmp(de->d_name, "..")) continue;
            snprintf(sp, sizeof sp, "%s/%s", src, de->d_name);
            snprintf(dp, sizeof dp, "%s/%s", dst, de->d_name);
            if (stat(sp, &st) != 0) continue;
            if (S_ISDIR(st.st_mode)) {
                if (copy_tree_rec(sp, dp) != 0) { closedir(d); return -1; }
            } else if (S_ISREG(st.st_mode)) {
                if (af_copy_file(sp, dp) != 0) { closedir(d); return -1; }
                /* Preserve execute bits (e.g. the test peer binary and
                 * replay scripts) so a copied package stays runnable. */
                chmod(dp, st.st_mode & 07777);
            }
        }
        closedir(d);
        return 0;
    }
    if (S_ISREG(st.st_mode)) return af_copy_file(src, dst);
    return 0;
}

int af_copy_tree(const char *src, const char *dst)
{
    return copy_tree_rec(src, dst);
}
