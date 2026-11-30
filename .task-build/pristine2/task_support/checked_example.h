#ifndef CHECKED_EXAMPLE_H
#define CHECKED_EXAMPLE_H
#include <stddef.h>
#include <stdint.h>
#include "config.h"
#include "funchook_internal.h"
/* Implement in examples/liveness_checked.c. Do not define main. */
int liveness_checked_example(funchook_t *f, const insn_t code[2], insn_t *out, size_t *words);
#endif
