// Copyright 2026. Use of this source code is governed by an MIT-style
// license that can be found in the LICENSE file.

#ifndef HASHMAP_FLOOD_H
#define HASHMAP_FLOOD_H

#include <stdbool.h>
#include <stddef.h>

#if defined(__cplusplus)
extern "C" {
#endif  // __cplusplus

// hashmap_flood is the optional ordered backing representation used by
// hashmap.c once a Robin Hood cluster would grow past the configured flood
// limit. It is a key-ordered AVL tree whose element records are stored
// inline at the end of each node (the same elsize used by hashmap).
//
// The hashmap owns the flood index and its lifetime; this module only
// implements the ordered structure and reports allocation failures so that
// hashmap.c can keep the Robin Hood representation intact on failure.

struct flood_index;

typedef int (*flood_compare_fn)(const void *a, const void *b, void *udata);

enum flood_set_result {
    FLOOD_OOM = -1,       // node allocation failed; index is unchanged/usable
    FLOOD_OK_NEW = 0,      // a new record was inserted
    FLOOD_OK_REPLACED = 1 // an existing record was replaced; spare holds old
};

// Creates an empty flood index. Returns NULL if the index itself cannot be
// allocated.
struct flood_index *flood_index_new(void *(*malloc_fn)(size_t),
                                   void (*free_fn)(void *));

// Destroys the index and every node. If elfree is non-NULL it is invoked
// once per stored element record (the same convention hashmap uses for
// clear/free). The index itself is freed with the allocator given at
// creation.
void flood_destroy(struct flood_index *f, size_t elsize,
                  void (*elfree)(void *item));

// Returns the stored record for key, or NULL when absent.
const void *flood_get(const struct flood_index *f, const void *key,
                      flood_compare_fn compare, void *udata);

// Inserts item (elsize bytes) or replaces the matching key. On replacement
// the previous record is copied into spare (which must have room for
// elsize bytes) and FLOOD_OK_REPLACED is returned. On allocation failure
// FLOOD_OOM is returned and the tree remains fully usable.
enum flood_set_result flood_set(struct flood_index *f, const void *item,
                               size_t elsize, flood_compare_fn compare,
                               void *udata, void *spare);

// Inserts a record whose key is known to be absent. Returns 0 on success
// and -1 on allocation failure (the partial tree is left consistent; the
// caller destroys the whole index on failure).
int flood_insert(struct flood_index *f, const void *item, size_t elsize,
                 flood_compare_fn compare, void *udata);

// Removes the record matching key. If found, the removed record is copied
// into spare and spare is returned; otherwise NULL is returned.
const void *flood_delete(struct flood_index *f, const void *key,
                         size_t elsize, flood_compare_fn compare,
                         void *udata, void *spare);

// Visits every key in ascending key order exactly once. Iterating stops
// early when iter returns false.
bool flood_scan(const struct flood_index *f,
                bool (*iter)(const void *item, void *udata), void *udata);

// Cursor-driven in-order iteration compatible with hashmap_iter's cursor
// convention: *cursor starts at 0 and is advanced per yielded record.
bool flood_iter_next(struct flood_index *f, size_t *cursor, void **item,
                     size_t elsize);

// Structural instrumentation (used by the regression tests to show
// logarithmic structure work rather than wall-clock timing).
size_t flood_height(const struct flood_index *f);
size_t flood_work(const struct flood_index *f);
size_t flood_rotations(const struct flood_index *f);

#if defined(__cplusplus)
}
#endif  // __cplusplus

#endif  // HASHMAP_FLOOD_H
