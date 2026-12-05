/*
 * write_probes.c - instrumented write probes for the auth trace self tests.
 *
 * This translation unit is compiled separately with
 *   -O0 -fsanitize-coverage=trace-pc-guard,trace-stores -fno-builtin
 * so every scalar store below reaches the sanitizer callbacks, and the
 * memcpy/memmove/memset calls are lowered to the overflow-checked bulk
 * entry points implemented by auth_trace.c.  It defines no main().
 *
 * These are tool self tests, not demonstrations of upstream bugs.
 */

#include <stddef.h>
#include <stdint.h>
#include <string.h>

/* Write the current value back to itself: the store must still be seen. */
void probe_scalar_same_value(uint8_t *p)
{
    volatile uint8_t *vp = p;
    uint8_t value = *vp;
    *vp = value;
}

/* Store a byte, then restore the original value. */
void probe_write_then_restore(uint8_t *p)
{
    volatile uint8_t *vp = p;
    uint8_t original = *vp;
    *vp = (uint8_t) 0x00;
    *vp = original;
}

/* A plain scalar store of a caller-supplied value. */
void probe_scalar_store(uint8_t *p, uint8_t value)
{
    *(volatile uint8_t *) p = value;
}

/* Bulk copy, possibly crossing a body/guard boundary. */
void probe_bulk_copy(uint8_t *dst, const uint8_t *src, size_t n)
{
    memcpy(dst, src, n);
}

/* Bulk fill. */
void probe_bulk_fill(uint8_t *dst, size_t n, uint8_t value)
{
    memset(dst, value, n);
}

/* Bulk overlapping move. */
void probe_bulk_move(uint8_t *dst, const uint8_t *src, size_t n)
{
    memmove(dst, src, n);
}

/* Zero-length bulk operations must remain no-ops. */
void probe_zero_length_copy(uint8_t *dst, const uint8_t *src)
{
    memcpy(dst, src, 0);
    memmove(dst, src, 0);
    memset(dst, 0x7f, 0);
}

/* Injection helpers used by the authentication adapter.  These run after
 * the real production call but before the real return value is consumed. */

void probe_inject_write_restore(uint8_t *p, uint8_t value)
{
    volatile uint8_t *vp = p;
    uint8_t original = *vp;
    *vp = value;
    *vp = original;
}

void probe_inject_store(uint8_t *p, uint8_t value)
{
    *(volatile uint8_t *) p = value;
}

void probe_inject_zero_prefix(uint8_t *p, size_t n)
{
    size_t i;
    for (i = 0; i < n; i++)
        *(volatile uint8_t *) (p + i) = 0;
}

/* A later illegal write into the post guard of a region body. */
void probe_inject_guard_touch(uint8_t *guard)
{
    volatile uint8_t *vp = guard;
    uint8_t original = *vp;
    *vp = (uint8_t) 0x00;
    *vp = original;
}

/* Rewrite a whole tag buffer and leave it at the 0xa5 prefill value. */
void probe_tag_scrub(uint8_t *tag, size_t n)
{
    size_t i;
    for (i = 0; i < n; i++)
        *(volatile uint8_t *) (tag + i) = 0x00;
    for (i = 0; i < n; i++)
        *(volatile uint8_t *) (tag + i) = 0xa5;
}
