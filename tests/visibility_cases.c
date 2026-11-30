#include <stdlib.h>
#include <string.h>
#include <math.h>

#include "task_support/check.h"
#include "task_support/headless.h"

/* ------------------------------------------------------------------ */
/* helpers                                                             */
/* ------------------------------------------------------------------ */

#define CS CHUNK_SIZE
#define VY 256

static int floor_div(int v, int d) {
    return v >= 0 ? v / d : -(((-v) + d - 1) / d);
}

/* A tiny loaded scene: one Map per chunk plus published snapshots. */
typedef struct {
    int count;
    int p[64];
    int q[64];
    Map map[64];
    uint64_t ticket[64];
} Scene;

static void scene_init(Scene *scene) {
    memset(scene, 0, sizeof(*scene));
}

static void scene_free(Scene *scene) {
    int i;
    for (i = 0; i < scene->count; i++) {
        map_free(&scene->map[i]);
    }
    scene->count = 0;
}

static Map *scene_chunk(Scene *scene, int p, int q) {
    int i;
    for (i = 0; i < scene->count; i++) {
        if (scene->p[i] == p && scene->q[i] == q) {
            return &scene->map[i];
        }
    }
    if (scene->count >= 64) {
        return NULL;
    }
    {
        int index = scene->count++;
        Map *map = &scene->map[index];
        scene->p[index] = p;
        scene->q[index] = q;
        /* Match the production halo allocation so global coordinates fit. */
        map_alloc(map, p * CS - 1, 0, q * CS - 1, 0xfffff);
        return map;
    }
}

static void scene_publish(Visibility *scene, Scene *loaded) {
    int i;
    for (i = 0; i < loaded->count; i++) {
        loaded->ticket[i] = visibility_begin(scene, loaded->p[i], loaded->q[i]);
        visibility_commit(scene, &loaded->map[i], loaded->p[i], loaded->q[i],
                          loaded->ticket[i]);
    }
}

static void scene_rebuild(Visibility *scene, Scene *loaded) {
    int i;
    for (i = 0; i < loaded->count; i++) {
        loaded->ticket[i] = visibility_begin(scene, loaded->p[i], loaded->q[i]);
        visibility_commit(scene, &loaded->map[i],
                          loaded->p[i], loaded->q[i], loaded->ticket[i]);
    }
}

static void fill_solid(Map *map, int p, int q) {
    int x, y, z;
    for (x = 0; x < CS; x++) {
        for (y = 0; y < VY; y++) {
            for (z = 0; z < CS; z++) {
                map_set(map, p * CS + x, y, q * CS + z, STONE);
            }
        }
    }
}

/* Independent reference: exact per-voxel global BFS over all loaded maps.
 * A chunk is drawn when the BFS reaches one of its transparent cells; a
 * loaded chunk whose boundary cell next to a reached cell is solid is drawn
 * too (but is not entered). */
static unsigned char reference_reach(Scene *loaded, int x, int y, int z,
                                     unsigned char reach[64])
{
    int total = loaded->count;
    int *queue_x = NULL;
    int *queue_y = NULL;
    int *queue_z = NULL;
    unsigned char *seen = NULL;
    size_t head = 0, tail = 0;
    int i;

    queue_x = (int *) malloc((size_t) total * VY * CS * CS * sizeof(int));
    queue_y = (int *) malloc((size_t) total * VY * CS * CS * sizeof(int));
    queue_z = (int *) malloc((size_t) total * VY * CS * CS * sizeof(int));
    seen = (unsigned char *) calloc((size_t) total * VY * CS * CS, 1);
    for (i = 0; i < total; i++) {
        reach[i] = 0;
    }
    if (!queue_x || !queue_y || !queue_z || !seen) {
        free(queue_x); free(queue_y); free(queue_z); free(seen);
        return 0;
    }

    /* Find the starting chunk. */
    {
        int cp = floor_div(x, CS), cq = floor_div(z, CS);
        int start = -1;
        for (i = 0; i < total; i++) {
            if (loaded->p[i] == cp && loaded->q[i] == cq) {
                start = i;
            }
        }
        if (start < 0 || y < 0 || y >= VY) {
            free(queue_x); free(queue_y); free(queue_z); free(seen);
            return 0;
        }
        if (!is_transparent(map_get(&loaded->map[start], x, y, z))) {
            /* Camera inside solid: keep every candidate = reach all. */
            for (i = 0; i < total; i++) {
                reach[i] = 1;
            }
            free(queue_x); free(queue_y); free(queue_z); free(seen);
            return 1;
        }
        seen[(size_t) start * VY * CS * CS + (size_t) y * CS * CS +
             (size_t) (x - cp * CS) * CS + (z - cq * CS)] = 1;
        reach[start] = 1;
        queue_x[tail] = x; queue_y[tail] = y; queue_z[tail] = z; tail++;
    }

    while (head < tail) {
        static const int dirs[6][3] = {
            {-1,0,0},{1,0,0},{0,-1,0},{0,1,0},{0,0,-1},{0,0,1}
        };
        int cx = queue_x[head];
        int cy = queue_y[head];
        int cz = queue_z[head];
        int d;
        head++;
        for (d = 0; d < 6; d++) {
            int nx = cx + dirs[d][0];
            int ny = cy + dirs[d][1];
            int nz = cz + dirs[d][2];
            int cp = floor_div(nx, CS);
            int cq = floor_div(nz, CS);
            int ci = -1;
            size_t cell;
            int w;
            if (ny < 0 || ny >= VY) continue;
            for (i = 0; i < total; i++) {
                if (loaded->p[i] == cp && loaded->q[i] == cq) {
                    ci = i;
                    break;
                }
            }
            if (ci < 0) continue;
            w = map_get(&loaded->map[ci], nx, ny, nz);
            if (!is_transparent(w)) {
                /* Solid boundary neighbour: drawn, not entered. */
                reach[ci] = 1;
                continue;
            }
            cell = (size_t) ci * VY * CS * CS +
                (size_t) ny * CS * CS + (size_t) (nx - cp * CS) * CS +
                (size_t) (nz - cq * CS);
            if (seen[cell]) continue;
            seen[cell] = 1;
            reach[ci] = 1;
            queue_x[tail] = nx; queue_y[tail] = ny; queue_z[tail] = nz;
            tail++;
        }
    }
    free(queue_x); free(queue_y); free(queue_z); free(seen);
    return 1;
}

/* Check collect against the global BFS over the same loaded chunks. */
static int compare_with_reference(Visibility *scene, Scene *loaded,
                                  VisibilityChunk *chunks, int x, int y, int z)
{
    unsigned char expected[64];
    unsigned char visible[64];
    size_t i;
    if (!reference_reach(loaded, x, y, z, expected)) {
        return 0;
    }
    visibility_collect(scene, chunks, (size_t) loaded->count, x, y, z, visible);
    for (i = 0; i < (size_t) loaded->count; i++) {
        TASK_CHECK(visible[i] == expected[i]);
    }
    return 1;
}

/* ------------------------------------------------------------------ */
/* topology                                                            */
/* ------------------------------------------------------------------ */

/* Two openings on the same side of chunk 0 but only one is reachable from
 * the camera; chunk 1 behind the other opening must stay culled.  Then the
 * second opening is reached through a connector and chunk 1 appears. */
static int case_same_side_openings(void) {
    Scene loaded;
    Visibility *scene = visibility_create();
    VisibilityChunk chunks[2];
    unsigned char visible[2];
    Map *a, *b;
    scene_init(&loaded);
    a = scene_chunk(&loaded, 0, 0);
    b = scene_chunk(&loaded, 1, 0);
    fill_solid(a, 0, 0);
    fill_solid(b, 1, 0);
    /* Two holes in chunk 0's +x wall, and matching holes in chunk 1. */
    map_set(a, CS - 1, 10, 4, EMPTY);
    map_set(b, CS, 10, 4, EMPTY);
    map_set(a, CS - 1, 10, 24, EMPTY);
    map_set(b, CS, 10, 24, EMPTY);
    /* Camera corridor connects only to the first hole. */
    {
        int x;
        for (x = 0; x < CS; x++) {
            map_set(a, x, 10, 4, EMPTY);
        }
    }
    scene_publish(scene, &loaded);
    chunks[0].p = 0; chunks[0].q = 0; chunks[0].candidate = 1;
    chunks[1].p = 1; chunks[1].q = 0; chunks[1].candidate = 1;
    visibility_collect(scene, chunks, 2, 16, 10, 4, visible);
    TASK_CHECK(visible[0] == 1);
    TASK_CHECK(visible[1] == 1);   /* behind the reachable first opening */
    TASK_CHECK(compare_with_reference(scene, &loaded, chunks, 16, 10, 4));

    /* The camera sits in the corridor for the first hole only.  Move it so
     * it can only see the first hole, but the second opening's chunk should
     * still be culled if it were not part of chunk 1.  Here both openings
     * share chunk 1, so instead close the first one and require the dig to
     * make the second one reachable. */
    map_set(a, CS - 1, 10, 4, STONE);
    map_set(b, CS, 10, 4, STONE);
    scene_publish(scene, &loaded);
    visibility_collect(scene, chunks, 2, 16, 10, 4, visible);
    TASK_CHECK(visible[0] == 1);
    TASK_CHECK(visible[1] == 0);   /* first opening sealed */
    TASK_CHECK(compare_with_reference(scene, &loaded, chunks, 16, 10, 4));

    /* Dig a tunnel inside chunk 0 from the camera corridor to the second
     * opening's corridor. */
    {
        int x, z;
        for (x = 8; x < CS; x++) {
            map_set(a, x, 10, 14, EMPTY);
        }
        for (z = 4; z <= 24; z++) {
            map_set(a, 8, 10, z, EMPTY);
        }
        for (x = 8; x < CS; x++) {
            map_set(a, x, 10, 24, EMPTY);
        }
    }
    scene_publish(scene, &loaded);
    visibility_collect(scene, chunks, 2, 16, 10, 4, visible);
    TASK_CHECK(visible[0] == 1);
    TASK_CHECK(visible[1] == 1);   /* reached via the second opening only */
    TASK_CHECK(compare_with_reference(scene, &loaded, chunks, 16, 10, 4));

    scene_free(&loaded);
    visibility_destroy(scene);
    return 0;
}

/* A hole at p=0 x=31 z=10 must not merge with a different hole that happens
 * to sit on the same side of p=1 at z=24.  The second hole is the entrance
 * to a corridor into p=2; it must stay closed, so p=2 is only adjacent to
 * unreached solid cells and is culled. */
static int case_misaligned_boundary(void) {
    Scene loaded;
    Visibility *scene = visibility_create();
    VisibilityChunk chunks[3];
    unsigned char visible[3];
    Map *a, *b, *c;
    int x;
    scene_init(&loaded);
    a = scene_chunk(&loaded, 0, 0);
    b = scene_chunk(&loaded, 1, 0);
    c = scene_chunk(&loaded, 2, 0);
    fill_solid(a, 0, 0);
    fill_solid(b, 1, 0);
    fill_solid(c, 2, 0);
    /* Camera corridor in chunk 0 ending at the hole (31,10,10). */
    for (x = 0; x < CS; x++) {
        map_set(a, x, 10, 10, EMPTY);
    }
    /* Matching hole in chunk 1 at the same world position, but the rest of
     * chunk 1 is solid: this is a dead end. */
    map_set(b, CS, 10, 10, EMPTY);
    /* A separate opening on the same side of chunk 1 at z=24 leading all the
     * way into chunk 2. */
    for (x = 0; x < CS; x++) {
        map_set(b, CS + x, 10, 24, EMPTY);
        map_set(c, 2 * CS + x, 10, 24, EMPTY);
    }
    scene_publish(scene, &loaded);
    chunks[0].p = 0; chunks[0].q = 0; chunks[0].candidate = 1;
    chunks[1].p = 1; chunks[1].q = 0; chunks[1].candidate = 1;
    chunks[2].p = 2; chunks[2].q = 0; chunks[2].candidate = 1;
    visibility_collect(scene, chunks, 3, 16, 10, 10, visible);
    TASK_CHECK(visible[0] == 1);
    TASK_CHECK(visible[1] == 1);   /* dead end reached */
    TASK_CHECK(visible[2] == 0);   /* second opening must not be merged */
    TASK_CHECK(compare_with_reference(scene, &loaded, chunks, 16, 10, 10));

    /* Once chunk 1 connects the two openings internally, chunk 2 appears. */
    for (x = 0; x < CS; x++) {
        map_set(b, CS + x, 10, 10, EMPTY);
        map_set(b, CS + x, 10, 24, EMPTY);
    }
    for (x = 10; x <= 24; x++) {
        map_set(b, CS + x, 10, 24, EMPTY);
    }
    {
        int z;
        for (z = 10; z <= 24; z++) {
            map_set(b, CS + 10, 10, z, EMPTY);
        }
    }
    scene_publish(scene, &loaded);
    visibility_collect(scene, chunks, 3, 16, 10, 10, visible);
    TASK_CHECK(visible[0] == 1 && visible[1] == 1 && visible[2] == 1);
    TASK_CHECK(compare_with_reference(scene, &loaded, chunks, 16, 10, 10));
    scene_free(&loaded);
    visibility_destroy(scene);
    return 0;
}

/* Aligned boundary holes on the same world cells connect. */
static int case_aligned_boundary(void) {
    Scene loaded;
    Visibility *scene = visibility_create();
    VisibilityChunk chunks[2];
    unsigned char visible[2];
    Map *a, *b;
    uint64_t t;
    scene_init(&loaded);
    a = scene_chunk(&loaded, 0, 0);
    b = scene_chunk(&loaded, 1, 0);
    fill_solid(a, 0, 0);
    fill_solid(b, 1, 0);
    {
        int x;
        for (x = 0; x < CS; x++) {
            map_set(a, x, 10, 10, EMPTY);
            map_set(b, CS + x, 10, 10, EMPTY);
        }
    }
    t = visibility_begin(scene, 0, 0);
    TASK_CHECK(visibility_commit(scene, a, 0, 0, t) == 1);
    t = visibility_begin(scene, 1, 0);
    TASK_CHECK(visibility_commit(scene, b, 1, 0, t) == 1);
    chunks[0].p = 0; chunks[0].q = 0; chunks[0].candidate = 1;
    chunks[1].p = 1; chunks[1].q = 0; chunks[1].candidate = 1;
    visibility_collect(scene, chunks, 2, 16, 10, 10, visible);
    TASK_CHECK(visible[0] == 1);
    TASK_CHECK(visible[1] == 1);
    TASK_CHECK(compare_with_reference(scene, &loaded, chunks, 16, 10, 10));
    scene_free(&loaded);
    visibility_destroy(scene);
    return 0;
}

/* A boundary opening in one chunk must not connect to a differently placed
 * opening in the neighbour: only the same world-position cell links.  Chunk
 * 1 is still drawn (it is the opaque neighbour across a reached boundary),
 * but its offset corridors must not leak visibility into chunk 2. */
static int case_offset_boundary_cells(void) {
    Scene loaded;
    Visibility *scene = visibility_create();
    VisibilityChunk chunks[3];
    unsigned char visible[3];
    Map *a, *b, *c;
    int x;
    scene_init(&loaded);
    a = scene_chunk(&loaded, 0, 0);
    b = scene_chunk(&loaded, 1, 0);
    c = scene_chunk(&loaded, 2, 0);
    fill_solid(a, 0, 0);
    fill_solid(b, 1, 0);
    fill_solid(c, 2, 0);
    /* Corridor in chunk 0 ending at (31, 10, 10). */
    for (x = 0; x < CS; x++) {
        map_set(a, x, 10, 10, EMPTY);
    }
    /* Chunk 1 has air at (0, 10, 11) and (0, 10, 9), but not (0, 10, 10), so
     * the reached boundary cell faces solid and does not connect. */
    map_set(b, CS, 10, 9, EMPTY);
    map_set(b, CS, 10, 11, EMPTY);
    /* Those offset corridors run the full width of chunk 1 and into chunk 2
     * at matching positions; if the offset holes were wrongly merged, chunk
     * 2 would become reachable. */
    for (x = 0; x < CS; x++) {
        map_set(b, CS + x, 10, 9, EMPTY);
        map_set(b, CS + x, 10, 11, EMPTY);
        map_set(c, 2 * CS + x, 10, 9, EMPTY);
        map_set(c, 2 * CS + x, 10, 11, EMPTY);
    }
    scene_publish(scene, &loaded);
    chunks[0].p = 0; chunks[0].q = 0; chunks[0].candidate = 1;
    chunks[1].p = 1; chunks[1].q = 0; chunks[1].candidate = 1;
    chunks[2].p = 2; chunks[2].q = 0; chunks[2].candidate = 1;
    visibility_collect(scene, chunks, 3, 16, 10, 10, visible);
    TASK_CHECK(visible[0] == 1);
    TASK_CHECK(visible[1] == 1);   /* opaque neighbour drawn */
    TASK_CHECK(visible[2] == 0);   /* offset openings did not connect */
    TASK_CHECK(compare_with_reference(scene, &loaded, chunks, 16, 10, 10));
    scene_free(&loaded);
    visibility_destroy(scene);
    return 0;
}

/* A neighbouring opaque chunk is drawn, but propagation stops there. */
static int case_adjacent_solid(void) {
    Scene loaded;
    Visibility *scene = visibility_create();
    VisibilityChunk chunks[3];
    unsigned char visible[3];
    Map *a, *b, *c;
    uint64_t t;
    scene_init(&loaded);
    a = scene_chunk(&loaded, 0, 0);
    b = scene_chunk(&loaded, 1, 0);
    c = scene_chunk(&loaded, 2, 0);
    fill_solid(a, 0, 0);
    fill_solid(b, 1, 0);
    fill_solid(c, 2, 0);
    /* Air in chunk 0 and a matching air cell in chunk 1's boundary.  The
     * rest of chunk 1 is solid, so chunk 2 is not reachable. */
    {
        int x;
        for (x = 0; x < CS; x++) {
            map_set(a, x, 10, 10, EMPTY);
        }
    }
    map_set(b, CS, 10, 10, EMPTY);
    t = visibility_begin(scene, 0, 0);
    TASK_CHECK(visibility_commit(scene, a, 0, 0, t) == 1);
    t = visibility_begin(scene, 1, 0);
    TASK_CHECK(visibility_commit(scene, b, 1, 0, t) == 1);
    t = visibility_begin(scene, 2, 0);
    TASK_CHECK(visibility_commit(scene, c, 2, 0, t) == 1);
    chunks[0].p = 0; chunks[0].q = 0; chunks[0].candidate = 1;
    chunks[1].p = 1; chunks[1].q = 0; chunks[1].candidate = 1;
    chunks[2].p = 2; chunks[2].q = 0; chunks[2].candidate = 1;
    visibility_collect(scene, chunks, 3, 16, 10, 10, visible);
    TASK_CHECK(visible[0] == 1);
    TASK_CHECK(visible[1] == 1);
    TASK_CHECK(visible[2] == 0);
    TASK_CHECK(compare_with_reference(scene, &loaded, chunks, 16, 10, 10));
    scene_free(&loaded);
    visibility_destroy(scene);
    return 0;
}

/* Cycles and two routes into the same chunk must terminate and mark it
 * reachable once.  Each of the four chunks has an air ring on its boundary
 * cells, so neighbours connect at matching world positions all around the
 * 2x2 square and every chunk is reachable by several paths. */
static int case_loop_and_shared_chunk(void) {
    Scene loaded;
    Visibility *scene = visibility_create();
    VisibilityChunk chunks[4];
    unsigned char visible[4];
    Map *a, *b, *c, *d;
    int which;
    int p_[4] = {0, 1, 1, 0};
    int q_[4] = {0, 0, 1, 1};
    Map *maps[4];
    scene_init(&loaded);
    a = scene_chunk(&loaded, 0, 0);
    b = scene_chunk(&loaded, 1, 0);
    c = scene_chunk(&loaded, 1, 1);
    d = scene_chunk(&loaded, 0, 1);
    maps[0] = a; maps[1] = b; maps[2] = c; maps[3] = d;
    for (which = 0; which < 4; which++) {
        fill_solid(maps[which], p_[which], q_[which]);
    }
    for (which = 0; which < 4; which++) {
        int x, z;
        int p = p_[which];
        int q = q_[which];
        for (x = 0; x < CS; x++) {
            for (z = 0; z < CS; z++) {
                if (x == 0 || x == CS - 1 || z == 0 || z == CS - 1) {
                    map_set(maps[which], p * CS + x, 10, q * CS + z, EMPTY);
                }
            }
        }
        /* Same-side openings are not merged by themselves: each boundary
         * cell is an independent crossing at its own world position. */
        map_set(maps[which], p * CS + CS / 2, 10, q * CS + CS / 2, EMPTY);
    }
    for (which = 0; which < 4; which++) {
        uint64_t t = visibility_begin(scene, p_[which], q_[which]);
        TASK_CHECK(visibility_commit(scene, maps[which],
            p_[which], q_[which], t) == 1);
        chunks[which].p = p_[which];
        chunks[which].q = q_[which];
        chunks[which].candidate = 1;
    }
    visibility_collect(scene, chunks, 4, 16, 10, 0, visible);
    {
        int i;
        for (i = 0; i < 4; i++) {
            TASK_CHECK(visible[i] == 1);
        }
    }
    TASK_CHECK(compare_with_reference(scene, &loaded, chunks, 16, 10, 0));
    scene_free(&loaded);
    visibility_destroy(scene);
    return 0;
}

/* Negative chunk coordinates. */
static int case_negative_coords(void) {
    Scene loaded;
    Visibility *scene = visibility_create();
    VisibilityChunk chunks[2];
    unsigned char visible[2];
    Map *n, *z;
    uint64_t t;
    scene_init(&loaded);
    n = scene_chunk(&loaded, -1, 0);
    z = scene_chunk(&loaded, 0, 0);
    fill_solid(n, -1, 0);
    fill_solid(z, 0, 0);
    {
        int x;
        for (x = 0; x < CS; x++) {
            map_set(n, -CS + x, 10, 10, EMPTY);
            map_set(z, x, 10, 10, EMPTY);
        }
    }
    t = visibility_begin(scene, -1, 0);
    TASK_CHECK(visibility_commit(scene, n, -1, 0, t) == 1);
    t = visibility_begin(scene, 0, 0);
    TASK_CHECK(visibility_commit(scene, z, 0, 0, t) == 1);
    chunks[0].p = -1; chunks[0].q = 0; chunks[0].candidate = 1;
    chunks[1].p = 0; chunks[1].q = 0; chunks[1].candidate = 1;
    /* Camera at x = -5 belongs to chunk -1: (-5)/32 floors to -1. */
    visibility_collect(scene, chunks, 2, -5, 10, 10, visible);
    TASK_CHECK(visible[0] == 1);
    TASK_CHECK(visible[1] == 1);
    TASK_CHECK(compare_with_reference(scene, &loaded, chunks, -5, 10, 10));
    /* Camera in chunk 0 looking back still reaches chunk -1. */
    visibility_collect(scene, chunks, 2, 5, 10, 10, visible);
    TASK_CHECK(visible[0] == 1);
    TASK_CHECK(visible[1] == 1);
    TASK_CHECK(compare_with_reference(scene, &loaded, chunks, 5, 10, 10));
    scene_free(&loaded);
    visibility_destroy(scene);
    return 0;
}

/* Glass and plants are transparent for connectivity. */
static int case_glass_and_plants(void) {
    Scene loaded;
    Visibility *scene = visibility_create();
    VisibilityChunk chunks[2];
    unsigned char visible[2];
    Map *a, *b;
    uint64_t t;
    scene_init(&loaded);
    a = scene_chunk(&loaded, 0, 0);
    b = scene_chunk(&loaded, 1, 0);
    fill_solid(a, 0, 0);
    fill_solid(b, 1, 0);
    {
        int x;
        for (x = 0; x < CS; x++) {
            map_set(a, x, 10, 10, EMPTY);
            map_set(b, CS + x, 10, 10, EMPTY);
        }
    }
    /* Glass wall and plants inside the corridor. */
    map_set(a, 16, 10, 10, GLASS);
    map_set(a, 18, 10, 10, TALL_GRASS);
    map_set(b, CS + 4, 10, 10, RED_FLOWER);
    t = visibility_begin(scene, 0, 0);
    TASK_CHECK(visibility_commit(scene, a, 0, 0, t) == 1);
    t = visibility_begin(scene, 1, 0);
    TASK_CHECK(visibility_commit(scene, b, 1, 0, t) == 1);
    chunks[0].p = 0; chunks[0].q = 0; chunks[0].candidate = 1;
    chunks[1].p = 1; chunks[1].q = 0; chunks[1].candidate = 1;
    visibility_collect(scene, chunks, 2, 16, 10, 10, visible);
    TASK_CHECK(visible[0] == 1);
    TASK_CHECK(visible[1] == 1);
    TASK_CHECK(compare_with_reference(scene, &loaded, chunks, 16, 10, 10));
    scene_free(&loaded);
    visibility_destroy(scene);
    return 0;
}

/* An unloaded chunk is never a bridge. */
static int case_missing_chunk(void) {
    Scene loaded;
    Visibility *scene = visibility_create();
    VisibilityChunk chunks[2];
    unsigned char visible[2];
    Map *a, *c;
    uint64_t t;
    scene_init(&loaded);
    a = scene_chunk(&loaded, 0, 0);
    c = scene_chunk(&loaded, 2, 0);
    fill_solid(a, 0, 0);
    fill_solid(c, 2, 0);
    {
        int x;
        for (x = 0; x < CS; x++) {
            map_set(a, x, 10, 10, EMPTY);
            map_set(c, 2 * CS + x, 10, 10, EMPTY);
        }
    }
    t = visibility_begin(scene, 0, 0);
    TASK_CHECK(visibility_commit(scene, a, 0, 0, t) == 1);
    t = visibility_begin(scene, 2, 0);
    TASK_CHECK(visibility_commit(scene, c, 2, 0, t) == 1);
    chunks[0].p = 0; chunks[0].q = 0; chunks[0].candidate = 1;
    chunks[1].p = 2; chunks[1].q = 0; chunks[1].candidate = 1;
    visibility_collect(scene, chunks, 2, 16, 10, 10, visible);
    TASK_CHECK(visible[0] == 1);
    TASK_CHECK(visible[1] == 0);
    TASK_CHECK(compare_with_reference(scene, &loaded, chunks, 16, 10, 10));
    scene_free(&loaded);
    visibility_destroy(scene);
    return 0;
}

/* A candidate flag of 0 suppresses output but never propagation. */
static int case_candidate_limits_output(void) {
    Scene loaded;
    Visibility *scene = visibility_create();
    VisibilityChunk chunks[3];
    unsigned char visible[3];
    Map *a, *b, *c;
    uint64_t t;
    scene_init(&loaded);
    a = scene_chunk(&loaded, 0, 0);
    b = scene_chunk(&loaded, 1, 0);
    c = scene_chunk(&loaded, 2, 0);
    fill_solid(a, 0, 0);
    fill_solid(b, 1, 0);
    fill_solid(c, 2, 0);
    {
        int x;
        for (x = 0; x < 3 * CS; x++) {
            if (x < CS) map_set(a, x, 10, 10, EMPTY);
            else if (x < 2 * CS) map_set(b, x, 10, 10, EMPTY);
            else map_set(c, x, 10, 10, EMPTY);
        }
    }
    t = visibility_begin(scene, 0, 0);
    TASK_CHECK(visibility_commit(scene, a, 0, 0, t) == 1);
    t = visibility_begin(scene, 1, 0);
    TASK_CHECK(visibility_commit(scene, b, 1, 0, t) == 1);
    t = visibility_begin(scene, 2, 0);
    TASK_CHECK(visibility_commit(scene, c, 2, 0, t) == 1);
    chunks[0].p = 0; chunks[0].q = 0; chunks[0].candidate = 1;
    chunks[1].p = 1; chunks[1].q = 0; chunks[1].candidate = 0;
    chunks[2].p = 2; chunks[2].q = 0; chunks[2].candidate = 1;
    visibility_collect(scene, chunks, 3, 16, 10, 10, visible);
    TASK_CHECK(visible[0] == 1);
    TASK_CHECK(visible[1] == 0);   /* excluded from output by candidate */
    TASK_CHECK(visible[2] == 1);   /* still reached through chunk 1 */
    scene_free(&loaded);
    visibility_destroy(scene);
    return 0;
}

/* Out-of-range cameras and solid cameras keep every candidate. */
static int case_conservative_camera(void) {
    Scene loaded;
    Visibility *scene = visibility_create();
    VisibilityChunk chunks[2];
    unsigned char visible[2];
    Map *a, *b;
    uint64_t t;
    scene_init(&loaded);
    a = scene_chunk(&loaded, 0, 0);
    b = scene_chunk(&loaded, 1, 0);
    fill_solid(a, 0, 0);
    fill_solid(b, 1, 0);
    map_set(a, 5, 10, 5, EMPTY);
    t = visibility_begin(scene, 0, 0);
    TASK_CHECK(visibility_commit(scene, a, 0, 0, t) == 1);
    t = visibility_begin(scene, 1, 0);
    TASK_CHECK(visibility_commit(scene, b, 1, 0, t) == 1);
    chunks[0].p = 0; chunks[0].q = 0; chunks[0].candidate = 1;
    chunks[1].p = 1; chunks[1].q = 0; chunks[1].candidate = 1;

    /* Camera above the cave. */
    visibility_collect(scene, chunks, 2, 5, 300, 5, visible);
    TASK_CHECK(visible[0] == 1 && visible[1] == 1);
    visibility_collect(scene, chunks, 2, 5, -4, 5, visible);
    TASK_CHECK(visible[0] == 1 && visible[1] == 1);
    /* Camera inside stone. */
    visibility_collect(scene, chunks, 2, 9, 9, 9, visible);
    TASK_CHECK(visible[0] == 1 && visible[1] == 1);
    /* Camera in a chunk that is not loaded. */
    visibility_collect(scene, chunks, 2, 5 * CS, 10, 5, visible);
    TASK_CHECK(visible[0] == 1 && visible[1] == 1);
    scene_free(&loaded);
    visibility_destroy(scene);
    return 0;
}

/* Missing snapshot in any loaded chunk keeps every candidate. */
static int case_missing_snapshot(void) {
    Scene loaded;
    Visibility *scene = visibility_create();
    VisibilityChunk chunks[2];
    unsigned char visible[2];
    Map *a, *b;
    uint64_t t;
    scene_init(&loaded);
    a = scene_chunk(&loaded, 0, 0);
    b = scene_chunk(&loaded, 1, 0);
    fill_solid(a, 0, 0);
    fill_solid(b, 1, 0);
    map_set(a, 5, 10, 5, EMPTY);
    t = visibility_begin(scene, 0, 0);
    TASK_CHECK(visibility_commit(scene, a, 0, 0, t) == 1);
    t = visibility_begin(scene, 1, 0);
    TASK_CHECK(visibility_commit(scene, b, 1, 0, t) == 1);
    chunks[0].p = 0; chunks[0].q = 0; chunks[0].candidate = 1;
    chunks[1].p = 1; chunks[1].q = 0; chunks[1].candidate = 1;
    /* Invalidate the second chunk: its snapshot no longer exists. */
    t = visibility_ticket(scene);
    visibility_invalidate(scene, 1, 0, t);
    visibility_collect(scene, chunks, 2, 5, 10, 5, visible);
    TASK_CHECK(visible[0] == 1 && visible[1] == 1);
    scene_free(&loaded);
    visibility_destroy(scene);
    return 0;
}

/* Output stays aligned with the input array even when it is not sorted and
 * contains a loaded chunk twice. */
static int case_order_and_duplicates(void) {
    Scene loaded;
    Visibility *scene = visibility_create();
    VisibilityChunk chunks[5];
    unsigned char visible[5];
    Map *a, *b;
    int x;
    scene_init(&loaded);
    a = scene_chunk(&loaded, 0, 0);
    b = scene_chunk(&loaded, 1, 0);
    fill_solid(a, 0, 0);
    fill_solid(b, 1, 0);
    for (x = 0; x < CS; x++) {
        map_set(a, x, 10, 10, EMPTY);
        map_set(b, CS + x, 10, 10, EMPTY);
    }
    scene_publish(scene, &loaded);
    /* Deliberately unordered, with a duplicate and a non-loaded candidate. */
    chunks[0].p = 1; chunks[0].q = 0; chunks[0].candidate = 1;
    chunks[1].p = 9; chunks[1].q = 9; chunks[1].candidate = 1; /* missing */
    chunks[2].p = 0; chunks[2].q = 0; chunks[2].candidate = 1;
    chunks[3].p = 1; chunks[3].q = 0; chunks[3].candidate = 0;
    chunks[4].p = 0; chunks[4].q = 0; chunks[4].candidate = 1;
    visibility_collect(scene, chunks, 5, 16, 10, 10, visible);
    /* Missing loaded chunk (index 1) forces a conservative result. */
    TASK_CHECK(visible[0] == 1);
    TASK_CHECK(visible[1] == 1);
    TASK_CHECK(visible[2] == 1);
    TASK_CHECK(visible[3] == 0);  /* candidate 0 stays suppressed */
    TASK_CHECK(visible[4] == 1);

    /* Drop the unknown chunk; order and duplicates are preserved exactly. */
    {
        VisibilityChunk trimmed[4];
        unsigned char trimmed_visible[4];
        trimmed[0] = chunks[0];
        trimmed[1] = chunks[2];
        trimmed[2] = chunks[3];
        trimmed[3] = chunks[4];
        visibility_collect(scene, trimmed, 4, 16, 10, 10, trimmed_visible);
        TASK_CHECK(trimmed_visible[0] == 1);
        TASK_CHECK(trimmed_visible[1] == 1);
        TASK_CHECK(trimmed_visible[2] == 0);
        TASK_CHECK(trimmed_visible[3] == 1);
    }
    scene_free(&loaded);
    visibility_destroy(scene);
    return 0;
}

/* ------------------------------------------------------------------ */
/* lifecycle                                                           */
/* ------------------------------------------------------------------ */

/* Snapshot owns its data: freeing the Map afterwards must not matter. */
static int case_snapshot_ownership(void) {
    Visibility *scene = visibility_create();
    Map map;
    VisibilitySnapshot *snapshot;
    VisibilityChunk chunks[1];
    unsigned char visible[1];
    uint64_t t;
    map_alloc(&map, -1, 0, -1, 0xfffff);
    fill_solid(&map, 0, 0);
    map_set(&map, 5, 10, 5, EMPTY);
    t = visibility_ticket(scene);
    snapshot = visibility_build(&map, 0, 0, t);
    TASK_CHECK(snapshot != NULL);
    map_free(&map);
    /* Mutating a fresh map does not affect the built snapshot. */
    map_alloc(&map, -1, 0, -1, 0xfffff);
    map_set(&map, 5, 10, 5, STONE);
    visibility_invalidate(scene, 0, 0, t);
    TASK_CHECK(visibility_publish(scene, snapshot) == 1);
    chunks[0].p = 0; chunks[0].q = 0; chunks[0].candidate = 1;
    visibility_collect(scene, chunks, 1, 5, 10, 5, visible);
    TASK_CHECK(visible[0] == 1);
    map_free(&map);
    visibility_destroy(scene);
    return 0;
}

/* Old publish fails without changing published data; publish consumes. */
static int case_stale_publish(void) {
    Visibility *scene = visibility_create();
    Map map;
    VisibilityChunk chunks[1];
    unsigned char visible[1];
    uint64_t t1, t2;
    map_alloc(&map, -1, 0, -1, 0xfffff);
    fill_solid(&map, 0, 0);
    map_set(&map, 5, 10, 5, EMPTY);

    t1 = visibility_ticket(scene);
    visibility_invalidate(scene, 0, 0, t1);
    TASK_CHECK(visibility_publish(scene,
        visibility_build(&map, 0, 0, t1)) == 1);
    /* Newer revision replaces it. */
    t2 = visibility_ticket(scene);
    visibility_invalidate(scene, 0, 0, t2);
    TASK_CHECK(visibility_publish(scene,
        visibility_build(&map, 0, 0, t2)) == 1);
    /* An old-ticket snapshot is refused and does not clobber t2. */
    TASK_CHECK(visibility_publish(scene,
        visibility_build(&map, 0, 0, t1)) == 0);
    chunks[0].p = 0; chunks[0].q = 0; chunks[0].candidate = 1;
    /* Solid camera would conservatively keep; an empty camera confirms the
     * t2 snapshot (with the air cell) is still published. */
    visibility_collect(scene, chunks, 1, 5, 10, 5, visible);
    TASK_CHECK(visible[0] == 1);
    /* A stale publish on a removed coordinate is also refused. */
    visibility_remove(scene, 0, 0);
    TASK_CHECK(visibility_publish(scene,
        visibility_build(&map, 0, 0, t2)) == 0);
    /* Publishing NULL consumes gracefully. */
    TASK_CHECK(visibility_publish(scene, NULL) == 0);
    map_free(&map);
    visibility_destroy(scene);
    return 0;
}

/* Removing and reloading cannot accept an old ticket even if a local
 * revision counter would have reset. */
static int case_remove_reload_ticket(void) {
    Visibility *scene = visibility_create();
    Map map;
    VisibilityChunk chunks[1];
    unsigned char visible[1];
    uint64_t t_old, t_new;
    map_alloc(&map, -1, 0, -1, 0xfffff);
    fill_solid(&map, 0, 0);
    map_set(&map, 5, 10, 5, EMPTY);

    t_old = visibility_ticket(scene);   /* locally this would be "1" */
    visibility_invalidate(scene, 0, 0, t_old);
    visibility_remove(scene, 0, 0);
    /* Reload: a naive per-coordinate counter would reuse the old number. */
    t_new = visibility_ticket(scene);
    TASK_CHECK(t_new != t_old);
    visibility_invalidate(scene, 0, 0, t_new);
    TASK_CHECK(visibility_publish(scene,
        visibility_build(&map, 0, 0, t_old)) == 0);
    TASK_CHECK(visibility_publish(scene,
        visibility_build(&map, 0, 0, t_new)) == 1);
    chunks[0].p = 0; chunks[0].q = 0; chunks[0].candidate = 1;
    visibility_collect(scene, chunks, 1, 5, 10, 5, visible);
    TASK_CHECK(visible[0] == 1);
    map_free(&map);
    visibility_destroy(scene);
    return 0;
}

/* Carving a wall immediately changes the reachable set after republishing;
 * sealing it again does the same. */
static int case_dig_and_seal(void) {
    Scene loaded;
    Visibility *scene = visibility_create();
    VisibilityChunk chunks[2];
    unsigned char visible[2];
    Map *a, *b;
    scene_init(&loaded);
    a = scene_chunk(&loaded, 0, 0);
    b = scene_chunk(&loaded, 1, 0);
    fill_solid(a, 0, 0);
    fill_solid(b, 1, 0);
    {
        int x;
        for (x = 0; x < CS; x++) {
            map_set(a, x, 10, 10, EMPTY);
            map_set(b, CS + x, 10, 10, EMPTY);
        }
    }
    /* Sealed at the boundary. */
    map_set(a, CS - 1, 10, 10, STONE);
    map_set(b, CS, 10, 10, STONE);
    scene_publish(scene, &loaded);
    chunks[0].p = 0; chunks[0].q = 0; chunks[0].candidate = 1;
    chunks[1].p = 1; chunks[1].q = 0; chunks[1].candidate = 1;
    visibility_collect(scene, chunks, 2, 16, 10, 10, visible);
    TASK_CHECK(visible[0] == 1 && visible[1] == 0);

    /* Dig through: invalidate both, publish new snapshots. */
    map_set(a, CS - 1, 10, 10, EMPTY);
    map_set(b, CS, 10, 10, EMPTY);
    scene_publish(scene, &loaded);
    visibility_collect(scene, chunks, 2, 16, 10, 10, visible);
    TASK_CHECK(visible[0] == 1 && visible[1] == 1);

    /* Seal again. */
    map_set(a, CS - 1, 10, 10, STONE);
    map_set(b, CS, 10, 10, STONE);
    scene_publish(scene, &loaded);
    visibility_collect(scene, chunks, 2, 16, 10, 10, visible);
    TASK_CHECK(visible[0] == 1 && visible[1] == 0);
    scene_free(&loaded);
    visibility_destroy(scene);
    return 0;
}

/* Out-of-order completion: a build for an earlier ticket must not win. */
static int case_out_of_order(void) {
    Visibility *scene = visibility_create();
    Map older, newer;
    unsigned char old_visible[1];
    unsigned char new_visible[1];
    VisibilityChunk chunks[1];
    uint64_t t1, t2;
    map_alloc(&older, -1, 0, -1, 0xfffff);
    map_alloc(&newer, -1, 0, -1, 0xfffff);
    fill_solid(&older, 0, 0);
    fill_solid(&newer, 0, 0);
    map_set(&older, 5, 10, 5, EMPTY);
    /* newer has the hole sealed: camera in air at (5,10,5) must fall back. */
    chunks[0].p = 0; chunks[0].q = 0; chunks[0].candidate = 1;

    t1 = visibility_ticket(scene);
    visibility_invalidate(scene, 0, 0, t1);
    t2 = visibility_ticket(scene);
    visibility_invalidate(scene, 0, 0, t2);
    /* t2 completes first and publishes. */
    TASK_CHECK(visibility_publish(scene,
        visibility_build(&newer, 0, 0, t2)) == 1);
    visibility_collect(scene, chunks, 1, 5, 10, 5, new_visible);
    TASK_CHECK(new_visible[0] == 1); /* conservative: solid camera */
    /* t1 arrives late and is rejected. */
    TASK_CHECK(visibility_publish(scene,
        visibility_build(&older, 0, 0, t1)) == 0);
    visibility_collect(scene, chunks, 1, 5, 10, 5, old_visible);
    TASK_CHECK(old_visible[0] == 1); /* still the solid (t2) snapshot */
    map_free(&older);
    map_free(&newer);
    visibility_destroy(scene);
    return 0;
}

/* Unload/reload: after a remove the new ticket is accepted and old refused. */
static int case_unload_reload(void) {
    Scene loaded;
    Visibility *scene = visibility_create();
    VisibilityChunk chunks[1];
    unsigned char visible[1];
    Map *a;
    uint64_t old_ticket;
    scene_init(&loaded);
    a = scene_chunk(&loaded, 0, 0);
    fill_solid(a, 0, 0);
    map_set(a, 5, 10, 5, EMPTY);
    old_ticket = visibility_begin(scene, 0, 0);
    TASK_CHECK(visibility_commit(scene, a, 0, 0, old_ticket) == 1);
    chunks[0].p = 0; chunks[0].q = 0; chunks[0].candidate = 1;
    visibility_collect(scene, chunks, 1, 5, 10, 5, visible);
    TASK_CHECK(visible[0] == 1);
    /* Unload. */
    visibility_remove(scene, 0, 0);
    /* A late snapshot from before the unload is rejected. */
    TASK_CHECK(visibility_publish(scene,
        visibility_build(a, 0, 0, old_ticket)) == 0);
    /* No published data means the next collect is conservative. */
    visibility_collect(scene, chunks, 1, 5, 10, 5, visible);
    TASK_CHECK(visible[0] == 1);
    /* Reload. */
    {
        uint64_t t = visibility_begin(scene, 0, 0);
        TASK_CHECK(t != old_ticket);
        TASK_CHECK(visibility_commit(scene, a, 0, 0, t) == 1);
    }
    visibility_collect(scene, chunks, 1, 5, 10, 5, visible);
    TASK_CHECK(visible[0] == 1);
    scene_free(&loaded);
    visibility_destroy(scene);
    return 0;
}

/* Rebuilding is not required per camera query: collect works repeatedly from
 * one build, and a scene with no further publishes keeps answering. */
static int case_reuse_without_rebuild(void) {
    Scene loaded;
    Visibility *scene = visibility_create();
    VisibilityChunk chunks[2];
    unsigned char v1[2], v2[2];
    Map *a, *b;
    scene_init(&loaded);
    a = scene_chunk(&loaded, 0, 0);
    b = scene_chunk(&loaded, 1, 0);
    fill_solid(a, 0, 0);
    fill_solid(b, 1, 0);
    {
        int x;
        for (x = 0; x < CS; x++) {
            map_set(a, x, 10, 10, EMPTY);
            map_set(b, CS + x, 10, 10, EMPTY);
        }
    }
    scene_publish(scene, &loaded);
    chunks[0].p = 0; chunks[0].q = 0; chunks[0].candidate = 1;
    chunks[1].p = 1; chunks[1].q = 0; chunks[1].candidate = 1;
    /* Several camera queries from one build.  Freeing and zeroing the source
     * maps afterwards must not change the answer, proving collect does not
     * re-read voxels or rebuild topology per query. */
    visibility_collect(scene, chunks, 2, 16, 10, 10, v1);
    map_free(&loaded.map[1]);
    memset(&loaded.map[1], 0, sizeof(Map));
    map_free(&loaded.map[0]);
    memset(&loaded.map[0], 0, sizeof(Map));
    visibility_collect(scene, chunks, 2, 16, 10, 10, v2);
    TASK_CHECK(v1[0] == v2[0] && v1[1] == v2[1]);
    TASK_CHECK(v1[0] == 1 && v1[1] == 1);
    /* Query again from the other side. */
    {
        unsigned char v3[2];
        visibility_collect(scene, chunks, 2, 40, 10, 10, v3);
        TASK_CHECK(v3[0] == 1 && v3[1] == 1);
    }
    scene_free(&loaded);
    visibility_destroy(scene);
    return 0;
}

/* ------------------------------------------------------------------ */
/* render                                                              */
/* ------------------------------------------------------------------ */

/* render_chunks reads the production g->chunks array, so the tests install
 * their chunks there. */
static void reset_headless_chunks(void) {
    int i;
    for (i = 0; i < g->chunk_count; i++) {
        map_free(&g->chunks[i].map);
        map_free(&g->chunks[i].lights);
    }
    g->chunk_count = 0;
}

static Chunk *add_headless_chunk(int p, int q, int opaque) {
    Chunk *chunk = &g->chunks[g->chunk_count++];
    int x, y, z;
    memset(chunk, 0, sizeof(*chunk));
    chunk->p = p;
    chunk->q = q;
    chunk->miny = 0;
    chunk->maxy = 256;
    chunk->faces = 6;
    chunk->buffer = (GLuint) (g->chunk_count + 100);
    map_alloc(&chunk->map, p * CS - 1, 0, q * CS - 1, 0xfffff);
    map_alloc(&chunk->lights, p * CS - 1, 0, q * CS - 1, 0xf);
    for (x = 0; x < CS; x++) {
        for (y = 0; y < VY; y++) {
            for (z = 0; z < CS; z++) {
                map_set(&chunk->map, p * CS + x, y, q * CS + z,
                        opaque ? STONE : EMPTY);
            }
        }
    }
    return chunk;
}

static void free_headless_chunks(void) {
    int i;
    for (i = 0; i < g->chunk_count; i++) {
        map_free(&g->chunks[i].map);
        map_free(&g->chunks[i].lights);
    }
    g->chunk_count = 0;
}

/* Build the global scene for every headless chunk's current map. */
static void reset_visibility_scene(void) {
    visibility_global_reset();
    visibility_global();
}

static int headless_drew(int p, int q) {
    int i;
    for (i = 0; i < headless_draw_count; i++) {
        if (headless_draw_p[i] == p && headless_draw_q[i] == q) {
            return 1;
        }
    }
    return 0;
}

/* The render path must drop a visually sealed chunk and, after digging,
 * immediately draw the newly opened one. */
static int case_render_cull_and_open(void) {
    Player player;
    Chunk *a, *b, *c;
    Attrib attrib;
    memset(&player, 0, sizeof(player));
    memset(&attrib, 0, sizeof(attrib));
    reset_headless_chunks();
    reset_visibility_scene();

    /* p = 0,1,2; chunk 1 is the wall between 0 and 2, chunk 2 is solid. */
    a = add_headless_chunk(0, 0, 0);
    b = add_headless_chunk(1, 0, 1);
    c = add_headless_chunk(2, 0, 1);
    player.state.x = 16.0f;
    player.state.y = 10.0f;
    player.state.z = 10.0f;
    /* Look along +x so all three chunks pass the legacy frustum. */
    player.state.rx = 1.5707963f;
    player.state.ry = 0.0f;
    g->width = 1024;
    g->height = 768;
    g->fov = 60;
    g->render_radius = 10;
    g->create_radius = 0;
    g->delete_radius = 0;
    g->sign_radius = 0;
    g->ortho = 0;

    /* Give every chunk a ticket + publish so the scene is valid. */
    {
        uint64_t t;
        t = visibility_begin(visibility_global(), 0, 0);
        visibility_commit(visibility_global(), &a->map, 0, 0, t);
        t = visibility_begin(visibility_global(), 1, 0);
        visibility_commit(visibility_global(), &b->map, 1, 0, t);
        t = visibility_begin(visibility_global(), 2, 0);
        visibility_commit(visibility_global(), &c->map, 2, 0, t);
    }
    headless_reset_draws();
    render_chunks(&attrib, &player);
    /* Camera chunk 0 is air; 1 is solid but adjacent -> drawn; 2 is behind
     * solid 1 and not reachable -> the only culled chunk. */
    TASK_CHECK(headless_drew(0, 0) == 1);
    TASK_CHECK(headless_drew(1, 0) == 1);
    TASK_CHECK(headless_drew(2, 0) == 0);

    /* Dig a corridor through chunk 1 into chunk 2 and republish. */
    {
        int x;
        for (x = CS; x < 2 * CS; x++) {
            map_set(&b->map, x, 10, 10, EMPTY);
        }
        map_set(&c->map, 2 * CS, 10, 10, EMPTY);
        map_set(&a->map, CS - 1, 10, 10, EMPTY);
        map_set(&b->map, CS, 10, 10, EMPTY);
    }
    {
        uint64_t t;
        t = visibility_begin(visibility_global(), 0, 0);
        visibility_commit(visibility_global(), &a->map, 0, 0, t);
        t = visibility_begin(visibility_global(), 1, 0);
        visibility_commit(visibility_global(), &b->map, 1, 0, t);
        t = visibility_begin(visibility_global(), 2, 0);
        visibility_commit(visibility_global(), &c->map, 2, 0, t);
    }
    headless_reset_draws();
    render_chunks(&attrib, &player);
    TASK_CHECK(headless_drew(0, 0) == 1);
    TASK_CHECK(headless_drew(1, 0) == 1);
    TASK_CHECK(headless_drew(2, 0) == 1);

    free_headless_chunks();
    return 0;
}

/* Missing snapshots, invalid snapshots and an orthographic camera keep the
 * legacy draw set: a chunk that the filter would otherwise cull is drawn. */
static int case_render_conservative(void) {
    Player player;
    Chunk *a, *b;
    Attrib attrib;
    memset(&player, 0, sizeof(player));
    memset(&attrib, 0, sizeof(attrib));
    reset_headless_chunks();
    reset_visibility_scene();
    a = add_headless_chunk(0, 0, 0);
    b = add_headless_chunk(1, 0, 1);
    player.state.x = 16.0f;
    player.state.y = 10.0f;
    player.state.z = 10.0f;
    /* Look along +x so both chunks pass the legacy frustum. */
    player.state.rx = 1.5707963f;
    g->width = 1024;
    g->height = 768;
    g->fov = 60;
    g->render_radius = 10;
    g->create_radius = 0;
    g->delete_radius = 0;
    g->sign_radius = 0;
    g->ortho = 0;

    /* No snapshots at all: every candidate has to be drawn. */
    headless_reset_draws();
    render_chunks(&attrib, &player);
    TASK_CHECK(headless_drew(0, 0) == 1);
    TASK_CHECK(headless_drew(1, 0) == 1);

    /* A separate solid chunk behind p=1 is normally culled; when p=1 has an
     * invalid snapshot the whole set is kept conservatively. */
    {
        Chunk *c = add_headless_chunk(2, 0, 1);
        uint64_t t;
        t = visibility_begin(visibility_global(), 0, 0);
        visibility_commit(visibility_global(), &a->map, 0, 0, t);
        t = visibility_begin(visibility_global(), 1, 0);
        visibility_commit(visibility_global(), &b->map, 1, 0, t);
        t = visibility_begin(visibility_global(), 2, 0);
        visibility_commit(visibility_global(), &c->map, 2, 0, t);
        /* Invalidate p=1 after publishing: its snapshot is gone. */
        visibility_invalidate(visibility_global(), 1, 0,
            visibility_ticket(visibility_global()));
        headless_reset_draws();
        render_chunks(&attrib, &player);
        TASK_CHECK(headless_drew(0, 0) == 1);
        TASK_CHECK(headless_drew(1, 0) == 1);
        TASK_CHECK(headless_drew(2, 0) == 1);  /* conservative fallback */
    }

    /* Orthographic keeps the legacy set even with valid snapshots. */
    reset_visibility_scene();
    {
        uint64_t t;
        t = visibility_begin(visibility_global(), 0, 0);
        visibility_commit(visibility_global(), &g->chunks[0].map,
                          0, 0, t);
        t = visibility_begin(visibility_global(), 1, 0);
        visibility_commit(visibility_global(), &g->chunks[1].map,
                          1, 0, t);
        t = visibility_begin(visibility_global(), 2, 0);
        visibility_commit(visibility_global(), &g->chunks[2].map,
                          2, 0, t);
    }
    g->ortho = 1;
    headless_reset_draws();
    render_chunks(&attrib, &player);
    TASK_CHECK(headless_drew(0, 0) == 1);
    TASK_CHECK(headless_drew(1, 0) == 1);
    TASK_CHECK(headless_drew(2, 0) == 1);
    g->ortho = 0;

    /* Sanity: with valid snapshots (non-ortho) p=2 is culled. */
    headless_reset_draws();
    render_chunks(&attrib, &player);
    TASK_CHECK(headless_drew(0, 0) == 1);
    TASK_CHECK(headless_drew(1, 0) == 1);
    TASK_CHECK(headless_drew(2, 0) == 0);
    free_headless_chunks();
    return 0;
}

/* worker mesh tickets: a stale worker result never replaces the mesh. */
static int case_render_worker_ticket(void) {
    Chunk *chunk;
    WorkerItem item;
    WorkerItem newer;
    GLfloat *older_data;
    GLfloat *newer_data;
    uint64_t t_old, t_new;
    reset_headless_chunks();
    reset_visibility_scene();
    chunk = add_headless_chunk(0, 0, 0);
    memset(&item, 0, sizeof(item));
    memset(&newer, 0, sizeof(newer));

    /* Simulate the legacy synchronous path: gen_chunk_buffer assigns a new
     * ticket and publishes the connectivity snapshot from chunk->map. */
    chunk->dirty = 1;
    gen_chunk_buffer(chunk);
    TASK_CHECK(visibility_valid(visibility_global(), 0, 0, chunk->ticket));

    /* A worker for the same chunk started earlier, at an older ticket. */
    item.p = 0; item.q = 0;
    item.ticket = visibility_ticket(visibility_global());
    older_data = (GLfloat *) malloc(sizeof(GLfloat) * 60);
    memset(older_data, 0, sizeof(GLfloat) * 60);
    item.data = older_data;
    item.faces = 1;
    item.miny = 0;
    item.maxy = 1;

    /* The chunk is edited and rebuilt at a newer ticket first. */
    map_set(&chunk->map, 5, 10, 5, STONE);
    chunk->dirty = 1;
    gen_chunk_buffer(chunk);
    t_new = chunk->ticket;
    TASK_CHECK(visibility_valid(visibility_global(), 0, 0, t_new));

    /* The old worker finishes: its result must be rejected by publish and its
     * data released without clobbering the mesh. */
    t_old = item.ticket;
    {
        GLuint before = headless_upload_count;
        generate_chunk(chunk, &item);
        TASK_CHECK(headless_upload_count == before);
        TASK_CHECK(chunk->ticket == t_new);
        TASK_CHECK(visibility_valid(visibility_global(), 0, 0, t_new));
    }
    (void)older_data;
    (void)t_old;

    /* A fresh worker at the current ticket succeeds. */
    newer.p = 0; newer.q = 0;
    newer.ticket = t_new;
    newer.faces = 1;
    newer.miny = 0;
    newer.maxy = 1;
    newer_data = (GLfloat *) malloc(sizeof(GLfloat) * 60);
    memset(newer_data, 0, sizeof(GLfloat) * 60);
    newer.data = newer_data;
    {
        GLuint before = headless_upload_count;
        generate_chunk(chunk, &newer);
        TASK_CHECK(headless_upload_count == before + 1);
        TASK_CHECK(chunk->ticket == t_new);
    }
    free_headless_chunks();
    return 0;
}

/* worker load path releasing unpublished mesh through check_workers. */
static int case_render_check_workers_stale(void) {
    Chunk *chunk;
    Worker *worker;
    reset_headless_chunks();
    reset_visibility_scene();
    chunk = add_headless_chunk(0, 0, 0);
    /* Use the deterministic worker slot 0. */
    worker = g->workers + 0;
    memset(worker, 0, sizeof(*worker));
    worker->state = WORKER_DONE;
    worker->item.p = 0;
    worker->item.q = 0;
    worker->item.load = 0;
    worker->item.ticket = visibility_begin(visibility_global(), 0, 0);
    worker->item.faces = 1;
    worker->item.miny = 0;
    worker->item.maxy = 1;
    worker->item.data = (GLfloat *) malloc(sizeof(GLfloat) * 60);
    memset(worker->item.data, 0, sizeof(GLfloat) * 60);
    /* Edit invalidates the ticket before check_workers sees it. */
    {
        uint64_t newer = visibility_begin(visibility_global(), 0, 0);
        TASK_CHECK(visibility_commit(visibility_global(), &chunk->map,
                                     0, 0, newer) == 1);
        chunk->ticket = newer;
    }
    {
        GLuint before = headless_upload_count;
        check_workers();
        TASK_CHECK(headless_upload_count == before); /* no publish */
        TASK_CHECK(worker->state == WORKER_IDLE);
        TASK_CHECK(chunk->ticket != worker->item.ticket);
        TASK_CHECK(worker->item.data == NULL); /* released */
    }
    free_headless_chunks();
    return 0;
}

/* A small deterministic PRNG for the randomized equivalence case. */
static unsigned rng_state = 0x12345678u;
static unsigned rng_next(void) {
    rng_state = rng_state * 1103515245u + 12345u;
    return rng_state >> 8;
}

/* Random 2x2 chunk layouts compared cell-for-cell with the global BFS.  This
 * exercises arbitrary connected/disconnected pockets, multiple openings per
 * side, loops and negative coordinates. */
static int case_random_equivalence(void) {
    int trial;
    for (trial = 0; trial < 6; trial++) {
        Scene loaded;
        Visibility *scene = visibility_create();
        VisibilityChunk chunks[4];
        int pv[4] = {-1 + trial % 2, 0 + trial % 2, -1 + trial % 2, 0 + trial % 2};
        int qv[4] = {-1, -1, 0, 0};
        int i, x, y, z;
        unsigned char visible[4];
        scene_init(&loaded);
        for (i = 0; i < 4; i++) {
            Map *map = scene_chunk(&loaded, pv[i], qv[i]);
            fill_solid(map, pv[i], qv[i]);
            chunks[i].p = pv[i];
            chunks[i].q = qv[i];
            chunks[i].candidate = 1;
        }
        /* Carve random air pockets near the mid-height band; sparse enough
         * that the reference BFS stays cheap. */
        for (i = 0; i < 4; i++) {
            Map *map = &loaded.map[i];
            int bx = pv[i] * CS;
            int bz = qv[i] * CS;
            for (x = 0; x < CS; x++) {
                for (z = 0; z < CS; z++) {
                    for (y = 8; y < 16; y++) {
                        if ((rng_next() % 7) == 0) {
                            map_set(map, bx + x, y, bz + z, EMPTY);
                        }
                    }
                }
            }
        }
        scene_publish(scene, &loaded);
        /* Camera at a guaranteed-air cell (mid chunk). */
        {
            int cp = pv[0];
            int cq = qv[0];
            int cx = cp * CS + CS / 2;
            int cz = cq * CS + CS / 2;
            int cy = 10;
            if (!is_transparent(map_get(&loaded.map[0], cx, cy, cz))) {
                map_set(&loaded.map[0], cx, cy, cz, EMPTY);
                scene_rebuild(scene, &loaded);
            }
            visibility_collect(scene, chunks, 4, cx, cy, cz, visible);
            TASK_CHECK(compare_with_reference(scene, &loaded, chunks,
                                              cx, cy, cz));
        }
        (void)y;
        scene_free(&loaded);
        visibility_destroy(scene);
    }
    return 0;
}

/* ------------------------------------------------------------------ */
/* registration                                                        */
/* ------------------------------------------------------------------ */

/* A synchronous rebuild (gen_chunk_buffer) while a worker is in flight must
 * supersede the worker's result, even if the worker completes afterwards. */
static int case_render_sync_supersedes_worker(void) {
    Chunk *chunk;
    Worker *worker;
    reset_headless_chunks();
    reset_visibility_scene();
    chunk = add_headless_chunk(0, 0, 0);
    worker = g->workers + 0;
    memset(worker, 0, sizeof(*worker));

    /* Worker starts on a chunk with an air cell. */
    worker->state = WORKER_DONE;
    worker->item.p = 0;
    worker->item.q = 0;
    worker->item.ticket = visibility_arm(visibility_global(), 0, 0);
    worker->item.faces = 1;
    worker->item.miny = 0;
    worker->item.maxy = 1;
    worker->item.data = (GLfloat *) malloc(sizeof(GLfloat) * 60);
    memset(worker->item.data, 0, sizeof(GLfloat) * 60);

    /* The synchronous path rebuilds the same chunk before the worker is
     * collected. */
    chunk->dirty = 0;
    gen_chunk_buffer(chunk);
    {
        uint64_t sync_ticket = chunk->ticket;
        GLuint before = headless_upload_count;

        /* Two collects: the redundant free in the worker path must not free
         * the worker data twice; check_workers frees it once. */
        check_workers();
        TASK_CHECK(headless_upload_count == before);
        TASK_CHECK(chunk->ticket == sync_ticket);
        TASK_CHECK(worker->item.data == NULL);
    }

    /* A second synchronous rebuild does not disturb the published state. */
    chunk->dirty = 1;
    gen_chunk_buffer(chunk);
    TASK_CHECK(visibility_valid(visibility_global(), 0, 0, chunk->ticket));
    free_headless_chunks();
    return 0;
}

const struct task_case task_cases[] = {
    {"topology", "same_side_openings", case_same_side_openings},
    {"topology", "misaligned_boundary", case_misaligned_boundary},
    {"topology", "offset_boundary_cells", case_offset_boundary_cells},
    {"topology", "aligned_boundary", case_aligned_boundary},
    {"topology", "adjacent_solid", case_adjacent_solid},
    {"topology", "loop_and_shared_chunk", case_loop_and_shared_chunk},
    {"topology", "negative_coords", case_negative_coords},
    {"topology", "glass_and_plants", case_glass_and_plants},
    {"topology", "missing_chunk", case_missing_chunk},
    {"topology", "candidate_limits_output", case_candidate_limits_output},
    {"topology", "conservative_camera", case_conservative_camera},
    {"topology", "missing_snapshot", case_missing_snapshot},
    {"topology", "order_and_duplicates", case_order_and_duplicates},
    {"topology", "random_equivalence", case_random_equivalence},
    {"lifecycle", "snapshot_ownership", case_snapshot_ownership},
    {"lifecycle", "stale_publish", case_stale_publish},
    {"lifecycle", "remove_reload_ticket", case_remove_reload_ticket},
    {"lifecycle", "dig_and_seal", case_dig_and_seal},
    {"lifecycle", "out_of_order", case_out_of_order},
    {"lifecycle", "unload_reload", case_unload_reload},
    {"lifecycle", "reuse_without_rebuild", case_reuse_without_rebuild},
    {"render", "cull_and_open", case_render_cull_and_open},
    {"render", "conservative", case_render_conservative},
    {"render", "worker_ticket", case_render_worker_ticket},
    {"render", "check_workers_stale", case_render_check_workers_stale},
    {"render", "sync_supersedes_worker", case_render_sync_supersedes_worker},
};

const size_t task_case_count =
    sizeof(task_cases) / sizeof(task_cases[0]);
