/* zckcat: verify a zchunk archive and write its decompressed contents to stdout.
 * Exit status: 0 on success, 1 if the archive is invalid or corrupt,
 * 2 on usage or I/O errors. */
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <zck.h>

#define BUF_SIZE 32768

int main(int argc, char **argv) {
    if(argc != 2) {
        fprintf(stderr, "usage: %s <file.zck>\n", argv[0]);
        return 2;
    }
    zck_set_log_level(ZCK_LOG_NONE);
    int fd = open(argv[1], O_RDONLY);
    if(fd < 0) { perror(argv[1]); return 2; }
    int status = 1;
    int diagnostic_printed = 0;
    char *buf = NULL;
    zckCtx *zck = zck_create();
    if(!zck) return 2;
    if(!zck_init_read(zck, fd))
        goto out;
    /* A detached header (\0ZHR1) carries no full body; zckcat restores a full
     * archive, so treat it as a file-level error rather than decoding whatever
     * body bytes happen to follow the header. */
    if(zck_is_detached_header(zck)) {
        fprintf(stderr, "zckcat: %s is a detached zchunk header, not a full "
                        "zchunk file\n", argv[1]);
        diagnostic_printed = 1;
        goto out;
    }
    int ret = zck_validate_data_checksum(zck);
    if(ret < 1)
        goto out;
    buf = malloc(BUF_SIZE);
    if(!buf) {
        fprintf(stderr, "zckcat: out of memory\n");
        status = 2;
        goto out;
    }
    while(1) {
        ssize_t n = zck_read(zck, buf, BUF_SIZE);
        if(n < 0)
            goto out;
        if(n == 0)
            break;
        if(write(STDOUT_FILENO, buf, n) != n) {
            perror("write");
            status = 2;
            goto out;
        }
    }
    if(!zck_close(zck))
        goto out;
    status = 0;
out:
    if(status == 1 && !diagnostic_printed) {
        const char *err = zck_get_error(zck);
        if(err && *err)
            fprintf(stderr, "zckcat: %s", err);
        else
            fprintf(stderr, "zckcat: invalid or inconsistent zchunk archive\n");
    }
    free(buf);
    zck_free(&zck);
    close(fd);
    return status;
}
