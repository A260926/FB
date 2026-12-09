/* zckpack: compress a file into a zchunk archive using libzck's auto-chunker.
 * usage: zckpack [-D dictfile] [-n] [-U] <input> <output.zck>
 *   -D  use a zstd dictionary
 *   -n  store chunks uncompressed
 *   -U  also record uncompressed chunk digests */
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <zck.h>

static char *slurp(const char *path, size_t *len) {
    FILE *f = fopen(path, "rb");
    if(!f) { perror(path); return NULL; }
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    char *b = malloc(n ? n : 1);
    if(b && fread(b, 1, n, f) != (size_t)n) { free(b); b = NULL; }
    fclose(f);
    *len = n;
    return b;
}

int main(int argc, char **argv) {
    const char *dict = NULL;
    int nocomp = 0, uncomp = 0, opt;
    while((opt = getopt(argc, argv, "D:nU")) != -1) {
        if(opt == 'D') dict = optarg;
        else if(opt == 'n') nocomp = 1;
        else if(opt == 'U') uncomp = 1;
        else return 2;
    }
    if(argc - optind != 2) {
        fprintf(stderr, "usage: %s [-D dict] [-n] [-U] <input> <output.zck>\n", argv[0]);
        return 2;
    }
    zck_set_log_level(ZCK_LOG_ERROR);
    size_t in_len = 0;
    char *in = slurp(argv[optind], &in_len);
    if(!in) return 2;
    int fd = open(argv[optind+1], O_TRUNC | O_WRONLY | O_CREAT, 0666);
    if(fd < 0) { perror(argv[optind+1]); return 2; }
    zckCtx *zck = zck_create();
    if(!zck || !zck_init_write(zck, fd)) goto fail;
    if(nocomp && !zck_set_ioption(zck, ZCK_COMP_TYPE, ZCK_COMP_NONE)) goto fail;
    if(uncomp && !zck_set_ioption(zck, ZCK_UNCOMP_HEADER, 1)) goto fail;
    if(dict) {
        size_t dl = 0;
        char *d = slurp(dict, &dl);
        if(!d || !zck_set_soption(zck, ZCK_COMP_DICT, d, dl)) goto fail;
        free(d);
    }
    if(in_len && zck_write(zck, in, in_len) < 0) goto fail;
    if(!zck_close(zck)) goto fail;
    zck_free(&zck);
    close(fd);
    free(in);
    return 0;
fail:
    fprintf(stderr, "zckpack: %s\n", zck ? zck_get_error(zck) : "out of memory");
    return 1;
}
