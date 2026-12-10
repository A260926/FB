/* Library-level differential probe: parse a CBOR file and convert to JSON
 * via cbor_value_to_json_advance() into an open_memstream, mirroring the
 * tests/tojson harness. Prints the CborError integer on stdout and writes
 * the captured JSON bytes to argv[3]. */
#define _POSIX_C_SOURCE 200809L
#include "cbor.h"
#include "cborjson.h"

#include <stdio.h>
#include <stdlib.h>

extern FILE *open_memstream(char **bufptr, size_t *sizeptr);

int main(int argc, char **argv)
{
    if (argc < 4) {
        fprintf(stderr, "usage: %s <cbor-file> <flags> <out-file>\n", argv[0]);
        return 2;
    }

    FILE *f = fopen(argv[1], "rb");
    if (!f) {
        perror("fopen");
        return 2;
    }
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        return 2;
    }
    long n = ftell(f);
    if (n < 0) {
        fclose(f);
        return 2;
    }
    if (fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        return 2;
    }

    unsigned char *buf = malloc(n ? (size_t)n : 1);
    if (!buf) {
        fclose(f);
        return 2;
    }
    size_t off = fread(buf, 1, (size_t)n, f);
    fclose(f);

    int flags = atoi(argv[2]);

    char *out = NULL;
    size_t size = 0;
    FILE *ms = open_memstream(&out, &size);
    if (!ms) {
        free(buf);
        return 2;
    }

    CborParser parser;
    CborValue value;
    CborError err = cbor_parser_init(buf, off, 0, &parser, &value);
    if (!err)
        err = cbor_value_to_json_advance(ms, &value, flags);
    if (fclose(ms) != 0 && err == CborNoError)
        err = CborErrorIO;

    FILE *o = fopen(argv[3], "wb");
    if (o) {
        fwrite(out, 1, size, o);
        fclose(o);
    }
    free(out);
    free(buf);

    printf("%d\n", (int)err);
    return 0;
}
