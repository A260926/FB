/*
 * Demonstrates the read-only snapshot audit on a 960-byte arena:
 * allocate a 64-byte and a 128-byte block, copy the external metadata
 * and audit the copy without ever dereferencing the stored arena pointer.
 */

#include "buddy_alloc.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(void) {
    const size_t arena_bytes = 960;
    const size_t alignment = 64;
    size_t metadata_bytes;
    unsigned char *arena;
    unsigned char *metadata;
    unsigned char *image;
    struct buddy *buddy;
    buddy_audit_report report;
    buddy_audit_status status;

    metadata_bytes = buddy_sizeof_alignment(arena_bytes, alignment);
    arena = (unsigned char *) malloc(arena_bytes);
    metadata = (unsigned char *) malloc(metadata_bytes);
    image = (unsigned char *) malloc(metadata_bytes);
    if (arena == NULL || metadata == NULL || image == NULL) {
        free(arena);
        free(metadata);
        free(image);
        return 1;
    }

    buddy = buddy_init_alignment(metadata, arena, arena_bytes, alignment);
    if (buddy == NULL) {
        return 1;
    }
    if (buddy_malloc(buddy, 64) == NULL || buddy_malloc(buddy, 128) == NULL) {
        return 1;
    }

    /* Copy the external metadata; the original allocator keeps running. */
    memcpy(image, metadata, metadata_bytes);

    status = buddy_audit_image(image, metadata_bytes, arena_bytes,
        alignment, NULL, 0, &report);
    if (status != BUDDY_AUDIT_NO_SPACE) {
        return 1;
    }

    printf("AUDIT_IMAGE_OK allocated=%zu free=%zu\n",
        report.allocated_bytes, report.free_bytes);

    free(image);
    free(metadata);
    free(arena);
    return 0;
}
