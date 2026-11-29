#ifndef CRAFT_VISIBILITY_CONTRACT_H
#define CRAFT_VISIBILITY_CONTRACT_H
#include <stdint.h>
#include <stddef.h>
#include "../src/map.h"
typedef struct Visibility Visibility;
typedef struct VisibilitySnapshot VisibilitySnapshot;
typedef struct { int p, q, candidate; } VisibilityChunk;
Visibility *visibility_create(void);
void visibility_destroy(Visibility *scene);
/* Unique across this scene's lifetime, including removed/reloaded coordinates. */
uint64_t visibility_ticket(Visibility *scene);
void visibility_invalidate(Visibility *scene, int p, int q, uint64_t revision);
VisibilitySnapshot *visibility_build(const Map *map, int p, int q, uint64_t revision);
void visibility_snapshot_free(VisibilitySnapshot *snapshot);
/* Always consumes snapshot. Returns 1 iff it publishes the expected revision. */
int visibility_publish(Visibility *scene, VisibilitySnapshot *snapshot);
void visibility_remove(Visibility *scene, int p, int q);
/* Camera is an integer voxel centre. Caller supplies count bytes in visible. */
void visibility_collect(const Visibility *scene, const VisibilityChunk *chunks,
    size_t count, int x, int y, int z, unsigned char *visible);
#endif
