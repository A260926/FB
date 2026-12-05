#ifndef WRITE_PROBES_H
#define WRITE_PROBES_H

#include <stddef.h>
#include <stdint.h>

/* Probe translation unit compiled with trace-stores instrumentation.
 * Every function here is a tool self test, not an upstream demonstration. */
void probe_scalar_same_value(uint8_t *p);
void probe_write_then_restore(uint8_t *p);
void probe_scalar_store(uint8_t *p, uint8_t value);
void probe_bulk_copy(uint8_t *dst, const uint8_t *src, size_t n);
void probe_bulk_fill(uint8_t *dst, size_t n, uint8_t value);
void probe_bulk_move(uint8_t *dst, const uint8_t *src, size_t n);
void probe_zero_length_copy(uint8_t *dst, const uint8_t *src);

void probe_inject_write_restore(uint8_t *p, uint8_t value);
void probe_inject_store(uint8_t *p, uint8_t value);
void probe_inject_zero_prefix(uint8_t *p, size_t n);
void probe_inject_guard_touch(uint8_t *guard);
void probe_tag_scrub(uint8_t *tag, size_t n);

#endif
