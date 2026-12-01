// Copyright 2020 Joshua J Baker. All rights reserved.
// Use of this source code is governed by an MIT-style
// license that can be found in the LICENSE file.

#ifndef HASHMAP_H
#define HASHMAP_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#if defined(__cplusplus)
extern "C" {
#endif  // __cplusplus

struct hashmap;

struct hashmap *hashmap_new(size_t elsize, size_t cap, uint64_t seed0, 
    uint64_t seed1, 
    uint64_t (*hash)(const void *item, uint64_t seed0, uint64_t seed1),
    int (*compare)(const void *a, const void *b, void *udata),
    void (*elfree)(void *item),
    void *udata);

struct hashmap *hashmap_new_with_allocator(void *(*malloc)(size_t), 
    void *(*realloc)(void *, size_t), void (*free)(void*), size_t elsize, 
    size_t cap, uint64_t seed0, uint64_t seed1,
    uint64_t (*hash)(const void *item, uint64_t seed0, uint64_t seed1),
    int (*compare)(const void *a, const void *b, void *udata),
    void (*elfree)(void *item),
    void *udata);

void hashmap_free(struct hashmap *map);
void hashmap_clear(struct hashmap *map, bool update_cap);
size_t hashmap_count(const struct hashmap *map);
bool hashmap_oom(struct hashmap *map);
const void *hashmap_get(const struct hashmap *map, const void *item);
const void *hashmap_set(struct hashmap *map, const void *item);
const void *hashmap_delete(struct hashmap *map, const void *item);
const void *hashmap_probe(struct hashmap *map, uint64_t position);
bool hashmap_scan(struct hashmap *map, bool (*iter)(const void *item, void *udata), void *udata);
bool hashmap_iter(struct hashmap *map, size_t *i, void **item);

uint64_t hashmap_sip(const void *data, size_t len, uint64_t seed0, uint64_t seed1);
uint64_t hashmap_murmur(const void *data, size_t len, uint64_t seed0, uint64_t seed1);
uint64_t hashmap_xxhash3(const void *data, size_t len, uint64_t seed0, uint64_t seed1);

const void *hashmap_get_with_hash(const struct hashmap *map, const void *key, uint64_t hash);
const void *hashmap_delete_with_hash(struct hashmap *map, const void *key, uint64_t hash);
const void *hashmap_set_with_hash(struct hashmap *map, const void *item, uint64_t hash);
void hashmap_set_grow_by_power(struct hashmap *map, size_t power);
void hashmap_set_load_factor(struct hashmap *map, double load_factor);

size_t hashmap_nbuckets(const struct hashmap *map);
const void *hashmap_bucket_item(const struct hashmap *map, size_t i);

// Optional HashDoS guard. When enabled on an empty map with a non-NULL
// strict-total-order compare, insertions that would push any Robin Hood
// probe distance past `limit` (a 1-based distance counted from the ideal
// bucket, range 1..32767) migrate the whole map, together with the
// triggering insertion, into an ordered balanced backing index. The guard
// stays armed across hashmap_clear(); hashmap_flooded() reports whether
// the ordered representation is currently in use (it returns to false only
// after hashmap_clear()).
//
// Returns true when the configuration was accepted. Returns false and
// leaves any previous configuration unchanged when map is NULL, the map
// is non-empty, compare is NULL, or limit is outside 1..32767.
bool hashmap_set_flood_limit(struct hashmap *map, size_t limit);
bool hashmap_flooded(const struct hashmap *map);

// Structural instrumentation for the flood representation. Returns 0 while
// the map uses the Robin Hood bucket representation. `work` is a
// cumulative count of ordered-tree node visits and `rotations` of AVL
// rebalancing rotations; `height` is the current tree height. These are
// test/diagnostic counters, not part of the operation contract.
size_t hashmap_flood_height(const struct hashmap *map);
size_t hashmap_flood_work(const struct hashmap *map);
size_t hashmap_flood_rotations(const struct hashmap *map);

// DEPRECATED: use `hashmap_new_with_allocator`
void hashmap_set_allocator(void *(*malloc)(size_t), void (*free)(void*));

#if defined(__cplusplus)
}
#endif  // __cplusplus

#endif  // HASHMAP_H
