/*
 * startup_probe: reproduce how long a short-lived process waits in tidesdb_open.
 *
 * Each run forks a child that opens the database, counts the keys visible in
 * the "orders" column family and then either closes cleanly (--clean) or
 * dies right away without closing (default), the way a supervisor kills a
 * worker that missed its readiness deadline. The parent prints the time every
 * run spent inside tidesdb_open, what the run could see, and the size of the
 * data directory afterwards.
 *
 * usage: startup_probe <db_dir> [runs] [--clean]
 */
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "db.h"

static double mono_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1e3 + t.tv_nsec / 1e6;
}

static double cpu_ms(void)
{
    struct rusage r;
    getrusage(RUSAGE_SELF, &r);
    return (r.ru_utime.tv_sec + r.ru_stime.tv_sec) * 1e3 +
           (r.ru_utime.tv_usec + r.ru_stime.tv_usec) / 1e3;
}

static unsigned long long dir_bytes(const char *dir)
{
    unsigned long long total = 0;
    DIR *d = opendir(dir);
    if (!d) return 0;
    struct dirent *e;
    while ((e = readdir(d)) != NULL)
    {
        char p[4096];
        struct stat st;
        snprintf(p, sizeof p, "%s/%s", dir, e->d_name);
        if (stat(p, &st) == 0 && S_ISREG(st.st_mode)) total += (unsigned long long)st.st_size;
    }
    closedir(d);
    return total;
}

static int child(const char *dir, int clean, int fd)
{
    tidesdb_config_t c = tidesdb_default_config();
    c.db_path = (char *)dir;
    c.log_level = TDB_LOG_NONE;
    c.memtable_sync_mode = TDB_SYNC_FULL;

    tidesdb_t *db = NULL;
    const double w0 = mono_ms(), c0 = cpu_ms();
    const int rc = tidesdb_open(&c, &db);
    const double w1 = mono_ms(), c1 = cpu_ms();
    if (rc != TDB_SUCCESS)
    {
        dprintf(fd, "ERR open %d\n", rc);
        _exit(3);
    }
    tidesdb_column_family_t *cf = tidesdb_get_column_family(db, "orders");
    long keys = -1;
    if (cf)
    {
        tidesdb_txn_t *tx = NULL;
        tidesdb_iter_t *it = NULL;
        if (tidesdb_txn_begin(db, &tx) == TDB_SUCCESS && tidesdb_iter_new(tx, cf, &it) == TDB_SUCCESS)
        {
            keys = 0;
            for (tidesdb_iter_seek_to_first(it); tidesdb_iter_valid(it); tidesdb_iter_next(it)) keys++;
            tidesdb_iter_free(it);
        }
        if (tx) tidesdb_txn_free(tx);
    }
    char **names = NULL;
    int ncf = 0;
    char cfs[256] = "";
    if (tidesdb_list_column_families(db, &names, &ncf) == TDB_SUCCESS)
    {
        for (int i = 0; i < ncf; i++)
        {
            if (strlen(cfs) + strlen(names[i]) + 2 < sizeof cfs)
            {
                if (i) strcat(cfs, ",");
                strcat(cfs, names[i]);
            }
            free(names[i]);
        }
        free(names);
    }
    dprintf(fd, "%.1f %.1f %ld %s\n", w1 - w0, c1 - c0, keys, cfs[0] ? cfs : "-");
    if (clean) tidesdb_close(db);
    _exit(0);
}

int main(int argc, char **argv)
{
    if (argc < 2)
    {
        fprintf(stderr, "usage: %s <db_dir> [runs] [--clean]\n", argv[0]);
        return 2;
    }
    const char *dir = argv[1];
    const int runs = argc > 2 && argv[2][0] != '-' ? atoi(argv[2]) : 5;
    int clean = 0;
    for (int i = 2; i < argc; i++)
        if (strcmp(argv[i], "--clean") == 0) clean = 1;

    printf("run  open_ms  open_cpu_ms  orders_keys  families  dir_bytes\n");
    for (int r = 1; r <= runs; r++)
    {
        int p[2];
        if (pipe(p) != 0) return 1;
        const pid_t pid = fork();
        if (pid == 0)
        {
            close(p[0]);
            child(dir, clean, p[1]);
        }
        close(p[1]);
        char buf[256] = {0};
        ssize_t n = read(p[0], buf, sizeof buf - 1);
        close(p[0]);
        int st = 0;
        waitpid(pid, &st, 0);
        if (n <= 0 || strncmp(buf, "ERR", 3) == 0)
        {
            printf("%3d  failed: %s", r, n > 0 ? buf : "no output\n");
            return 1;
        }
        double w, cms;
        long keys;
        char fams[256] = "";
        sscanf(buf, "%lf %lf %ld %255s", &w, &cms, &keys, fams);
        printf("%3d  %7.1f  %11.1f  %11ld  %-8s  %llu\n", r, w, cms, keys, fams, dir_bytes(dir));
        fflush(stdout);
    }
    return 0;
}
