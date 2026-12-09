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
    char *buf = NULL;
    zckCtx *zck = zck_create();
    if(!zck) return 2;
    if(!zck_init_read(zck, fd))
        goto out;
    int ret = zck_validate_data_checksum(zck);
    if(ret < 1) {
        if(ret == -1)
            fprintf(stderr, "zckcat: data checksum failed verification\n");
        goto out;
    }
    buf = malloc(BUF_SIZE);
    if(!buf) { status = 2; goto out; }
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
    if(status == 1 && zck_is_error(zck))
        fprintf(stderr, "zckcat: %s\n", zck_get_error(zck));
    free(buf);
    zck_free(&zck);
    close(fd);
    return status;
}
