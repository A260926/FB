#ifndef CRAFT_VISIBILITY_H
#define CRAFT_VISIBILITY_H

/*
 * The canonical declarations live in task_support/visibility_contract.h; the
 * repeated declarations below keep the production build independent of the
 * test-support include path.  Including the contract here documents that the
 * two stay in sync (the include path is relative to this file).
 */
#if defined(__has_include)
#  if __has_include("../task_support/visibility_contract.h")
#    include "../task_support/visibility_contract.h"
#  endif
#endif

#ifndef CRAFT_VISIBILITY_CONTRACT_H
/* Mirror of task_support/visibility_contract.h. */
#include <stdint.h>
#include <stddef.h>

#include "map.h"

typedef struct Visibility Visibility;
typedef struct VisibilitySnapshot VisibilitySnapshot;
typedef struct { int p, q, candidate; } VisibilityChunk;

Visibility *visibility_create(void);
void visibility_destroy(Visibility *scene);
uint64_t visibility_ticket(Visibility *scene);
void visibility_invalidate(Visibility *scene, int p, int q, uint64_t revision);
VisibilitySnapshot *visibility_build(const Map *map, int p, int q, uint64_t revision);
void visibility_snapshot_free(VisibilitySnapshot *snapshot);
int visibility_publish(Visibility *scene, VisibilitySnapshot *snapshot);
void visibility_remove(Visibility *scene, int p, int q);
void visibility_collect(const Visibility *scene, const VisibilityChunk *chunks,
    size_t count, int x, int y, int z, unsigned char *visible);
#endif /* CRAFT_VISIBILITY_CONTRACT_H */

/*
 * Production integration helpers.  These are not part of the test contract;
 * they let main.c bind connectivity snapshots to worker tickets without
 * re-implementing topology there.
 */

/* Lazily created scene shared by the windowed build. */
Visibility *visibility_global(void);
void visibility_global_reset(void);
/* Drop published snapshots but keep tickets monotonic across a world reset. */
void visibility_global_restart(void);

/* Allocate a scene-monotonic ticket and mark (p, q) invalid at that revision. */
uint64_t visibility_begin(Visibility *scene, int p, int q);

/* Same ticket bump, but keep the currently published snapshot.  Used when a
 * rebuild is dispatched without changing voxels. */
uint64_t visibility_arm(Visibility *scene, int p, int q);

/* 1 iff (p, q) is still expected at this ticket (not edited/removed since). */
int visibility_valid(const Visibility *scene, int p, int q, uint64_t ticket);

/* Build a snapshot for this revision and publish it.  Returns 1 when the
 * snapshot was accepted (it is always consumed). */
int visibility_commit(Visibility *scene, const Map *map,
                      int p, int q, uint64_t ticket);

#endif
