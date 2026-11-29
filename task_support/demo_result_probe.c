#include "libdeflate.h"
#include "task_support/periodic_predicate.h"
#include <stdio.h>
int main(void) {
    unsigned char input[128], out[64]; struct libdeflate_token tokens[64];
    struct periodic_match matches[64]; size_t n, used = 0, no = 0, nt = 0, nm = 0, i;
    FILE *f = fopen(".task-build/reduced.deflate", "rb");
    if (!f) return 1;
    n = fread(input, 1, sizeof input, f);
    if (ferror(f) || !feof(f)) { fclose(f); return 2; } fclose(f);
    if (!n || n >= 12) return 3;
    struct libdeflate_decompressor *d = libdeflate_alloc_decompressor();
    if (!d) return 4;
    int status = libdeflate_deflate_trace(d,input,n,out,sizeof out,tokens,64,&nt,&used,&no);
    libdeflate_free_decompressor(d);
    if (status != LIBDEFLATE_SUCCESS || used != n || no != 9 ||
        nt > 64 || memcmp(out,"ABCABCABC",9)) return 5;
    for (i = 0; i < nt; ++i) if (tokens[i].distance) {
        matches[nm++] = (struct periodic_match){tokens[i].out_offset,tokens[i].length,tokens[i].distance};
    }
    if (!periodic_keep(out,no,matches,nm)) return 6;
    puts("DEMO_RESULT_COMPLETE decoded=9 overlap=1 smaller=1"); return 0;
}
