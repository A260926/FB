#include <stdint.h>
#include <stddef.h>
#include "config.h"
#include "funchook_internal.h"
#include "checked_example.h"

int liveness_checked_example(funchook_t *f, const insn_t code[2], insn_t *out, size_t *words)
{
    ip_displacement_t disp;
    int rv;
    if (words != NULL) {
        *words = 0;
    }
    rv = funchook_make_trampoline_checked(f, &disp, code, 2 * sizeof(insn_t), 0, out, words);
    return rv;
}
