#ifndef PERIODIC_PREDICATE_H
#define PERIODIC_PREDICATE_H
#include <stddef.h>
#include <string.h>
/* Observed match intervals only. The caller obtains them from production trace. */
struct periodic_match { size_t out_offset; unsigned length, distance; };
static int periodic_keep(const unsigned char *out, size_t n,
                         const struct periodic_match *matches, size_t count) {
    static const unsigned char pattern[] = "ABCABCABC";
    size_t s, i;
    if (!out || n < 9 || (count && !matches)) return 0;
    for (s = 0; s <= n - 9; ++s) {
        if (memcmp(out + s, pattern, 9)) continue;
        for (i = 0; i < count; ++i) {
            size_t relative;
            const struct periodic_match *m = &matches[i];
            if (m->out_offset < s) continue;
            relative = m->out_offset - s;
            if (relative > 9 || m->length > 9 - relative) continue;
            if (m->length >= 3 && m->length <= 258 && m->distance >= 1 &&
                m->distance <= 32768 && m->length > m->distance) return 1;
        }
    }
    return 0;
}
#endif
