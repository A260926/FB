#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { width = 64, height = 48, frames = 8, bytes = width * height * 3 / 2 };

int main(int argc, char **argv) {
    unsigned char original[bytes], filtered[bytes];
    unsigned equal[2] = {0, 0}, rows[2] = {0, 0};
    FILE *a, *b;

    if (argc != 4) return 2;
    a = fopen(argv[2], "rb");
    b = fopen(argv[3], "rb");
    if (!a || !b) return 2;

    for (int frame = 0; frame < frames; ++frame) {
        size_t offset = 0;
        if (fread(original, 1, bytes, a) != bytes ||
            fread(filtered, 1, bytes, b) != bytes) return 2;
        for (int plane = 0; plane < 3; ++plane) {
            int w = plane == 0 ? width : width / 2;
            int h = plane == 0 ? height : height / 2;
            for (int y = 0; y < h; ++y) {
                equal[y % 2] += memcmp(original + offset, filtered + offset, w) == 0;
                rows[y % 2]++;
                offset += w;
            }
        }
    }

    if (fgetc(a) != EOF || fgetc(b) != EOF || ferror(a) || ferror(b)) return 2;
    fclose(a);
    fclose(b);
    if (strcmp(argv[1], "progressive") == 0 &&
        (equal[0] != rows[0] || equal[1] != rows[1])) return 1;
    printf("impeg2d %s frames=%d unchanged-even=%u/%u unchanged-odd=%u/%u\n",
           argv[1], frames, equal[0], rows[0], equal[1], rows[1]);
    return 0;
}
