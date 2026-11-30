#include <stdlib.h>
#include <string.h>
#include <stdint.h>

#include "visibility.h"
#include "config.h"
#include "item.h"

/*
 * Per-chunk air topology cache.
 *
 * A snapshot owns a private copy of the chunk's connectivity: the six
 * neighbour components of transparent (air) cells, plus, for every
 * component and each of the four horizontal sides, the boundary cells
 * through which a neighbour at the same world position could be reached.
 * Later camera queries therefore walk a tiny component graph; they never
 * re-run a per-voxel flood fill and never touch the source Map again.
 *
 * The scene keeps one published snapshot per coordinate together with the
 * revision that is currently expected for that coordinate.  Revisions are
 * scene-monotonic tickets, never per-coordinate counters that could reset.
 */

#define VIS_HEIGHT 256
#define VIS_XZ CHUNK_SIZE
#define VIS_N (VIS_XZ * VIS_HEIGHT * VIS_XZ)
#define VIS_SOLID8 0xffu
#define VIS_SOLID16 ((unsigned short)0xffff)
/* Component ids fit in one byte unless a chunk holds an unusual number of
 * disjoint air pockets. */
#define VIS_MAX8 0xfeu
/* x and z are local chunk columns (0..31), y is the full world column
 * (0..255). */
#define VIS_CELL(x, y, z) \
    (((unsigned) (y) << 10) | ((unsigned) (x) << 5) | (unsigned) (z))
#define VIS_CELL_X(cell) (((cell) >> 5) & 31)
#define VIS_CELL_Y(cell) ((cell) >> 10)
#define VIS_CELL_Z(cell) ((cell) & 31)

/* Side directions: -x, +x, -z, +z. */
#define VIS_SIDES 4

static int vis_floor_div(int v, int d) {
    if (v >= 0) {
        return v / d;
    }
    return -(((-v) + d - 1) / d);
}

typedef struct {
    int p;
    int q;
    uint64_t revision;
    VisibilitySnapshot *published;
} VisEntry;

struct Visibility {
    uint64_t next_ticket;
    VisEntry *entries;
    size_t count;
    size_t cap;
};

struct VisibilitySnapshot {
    int p;
    int q;
    uint64_t revision;
    int ncomps;
    int wide;               /* 0: comp8, 1: comp16 */
    unsigned char *comp8;   /* per-voxel component, VIS_SOLID8 = opaque */
    unsigned short *comp16; /* per-voxel component, VIS_SOLID16 = opaque */
    /* For side s and component c, boundary cells are
     * side_cells[s][side_offset[s][c] .. side_offset[s][c + 1]]. */
    int *side_offset[VIS_SIDES];
    int *side_cells[VIS_SIDES];
};

static int vis_snapshot_label(const VisibilitySnapshot *snapshot, int cell) {
    if (snapshot->wide) {
        return snapshot->comp16[cell];
    }
    return snapshot->comp8[cell];
}

static int vis_snapshot_solid(const VisibilitySnapshot *snapshot) {
    return snapshot->wide ? (int) VIS_SOLID16 : (int) VIS_SOLID8;
}

/* ------------------------------------------------------------------ */
/* scene bookkeeping                                                   */
/* ------------------------------------------------------------------ */

Visibility *visibility_create(void) {
    Visibility *scene = (Visibility *) calloc(1, sizeof(Visibility));
    if (!scene) {
        return NULL;
    }
    scene->next_ticket = 0;
    return scene;
}

void visibility_destroy(Visibility *scene) {
    size_t i;
    if (!scene) {
        return;
    }
    for (i = 0; i < scene->count; i++) {
        visibility_snapshot_free(scene->entries[i].published);
    }
    free(scene->entries);
    free(scene);
}

uint64_t visibility_ticket(Visibility *scene) {
    if (!scene) {
        return 0;
    }
    scene->next_ticket++;
    if (scene->next_ticket == 0) {
        scene->next_ticket = 1;
    }
    return scene->next_ticket;
}

static int vis_entry_find(const Visibility *scene, int p, int q) {
    size_t i;
    if (!scene) {
        return -1;
    }
    for (i = 0; i < scene->count; i++) {
        if (scene->entries[i].p == p && scene->entries[i].q == q) {
            return (int) i;
        }
    }
    return -1;
}

static int vis_entry_ensure(Visibility *scene, int p, int q) {
    int index = vis_entry_find(scene, p, q);
    VisEntry *grown;
    if (!scene) {
        return -1;
    }
    if (index >= 0) {
        return index;
    }
    if (scene->count == scene->cap) {
        size_t cap = scene->cap ? scene->cap * 2 : 32;
        grown = (VisEntry *) realloc(scene->entries, cap * sizeof(VisEntry));
        if (!grown) {
            return -1;
        }
        scene->entries = grown;
        scene->cap = cap;
    }
    index = (int) scene->count++;
    memset(&scene->entries[index], 0, sizeof(VisEntry));
    scene->entries[index].p = p;
    scene->entries[index].q = q;
    return index;
}

void visibility_invalidate(Visibility *scene, int p, int q, uint64_t revision) {
    int index = vis_entry_ensure(scene, p, q);
    if (index < 0) {
        return;
    }
    visibility_snapshot_free(scene->entries[index].published);
    scene->entries[index].published = NULL;
    scene->entries[index].revision = revision;
}

void visibility_remove(Visibility *scene, int p, int q) {
    int index = vis_entry_find(scene, p, q);
    if (index < 0) {
        return;
    }
    visibility_snapshot_free(scene->entries[index].published);
    scene->entries[index] = scene->entries[scene->count - 1];
    scene->count--;
}

/* ------------------------------------------------------------------ */
/* snapshots                                                           */
/* ------------------------------------------------------------------ */

void visibility_snapshot_free(VisibilitySnapshot *snapshot) {
    int s;
    if (!snapshot) {
        return;
    }
    for (s = 0; s < VIS_SIDES; s++) {
        free(snapshot->side_offset[s]);
        free(snapshot->side_cells[s]);
    }
    free(snapshot->comp8);
    free(snapshot->comp16);
    free(snapshot);
}

/* Fill comp[] with component ids; returns the number of components or -1. */
static int vis_label_components(const Map *map, int p, int q,
                                unsigned short *comp)
{
    unsigned char *solid = (unsigned char *) calloc(VIS_N, 1);
    int *stack = (int *) malloc(VIS_N * sizeof(int));
    int ncomps = 0;
    int x0 = p * CHUNK_SIZE;
    int z0 = q * CHUNK_SIZE;
    unsigned i;

    if (!solid || !stack) {
        free(solid);
        free(stack);
        return -1;
    }
    for (i = 0; i < VIS_N; i++) {
        comp[i] = VIS_SOLID16;
    }

    /* Only the chunk's own coordinate range belongs to it.  Neighbouring
     * entries (and negative-weight halo copies) outside the range are
     * ignored. */
    if (map && map->data) {
        unsigned int mask = map->mask;
        for (i = 0; i <= mask; i++) {
            const MapEntry *entry = map->data + i;
            int ex, ey, ez;
            if (EMPTY_ENTRY(entry)) {
                continue;
            }
            ex = (int) entry->e.x + map->dx;
            ey = (int) entry->e.y + map->dy;
            ez = (int) entry->e.z + map->dz;
            if (ex < x0 || ex >= x0 + CHUNK_SIZE) {
                continue;
            }
            if (ez < z0 || ez >= z0 + CHUNK_SIZE) {
                continue;
            }
            if (ey < 0 || ey >= VIS_HEIGHT) {
                continue;
            }
            if (!is_transparent((int) entry->e.w)) {
                solid[VIS_CELL(ex - x0, ey, ez - z0)] = 1;
            }
        }
    }

    /* Six-neighbour components of the transparent cells. */
    for (i = 0; i < VIS_N; i++) {
        int top;
        if (solid[i] || comp[i] != VIS_SOLID16) {
            continue;
        }
        if (ncomps >= (int) VIS_SOLID16) {
            free(solid);
            free(stack);
            return -1;
        }
        top = 0;
        stack[top++] = (int) i;
        comp[i] = (unsigned short) ncomps;
        while (top > 0) {
            int cell = stack[--top];
            int cx = VIS_CELL_X(cell);
            int cy = VIS_CELL_Y(cell);
            int cz = VIS_CELL_Z(cell);
            static const int dirs[6][3] = {
                {-1, 0, 0}, {1, 0, 0}, {0, -1, 0},
                {0, 1, 0}, {0, 0, -1}, {0, 0, 1}
            };
            int d;
            for (d = 0; d < 6; d++) {
                int nx = cx + dirs[d][0];
                int ny = cy + dirs[d][1];
                int nz = cz + dirs[d][2];
                int nidx;
                if (nx < 0 || nx >= CHUNK_SIZE) continue;
                if (ny < 0 || ny >= VIS_HEIGHT) continue;
                if (nz < 0 || nz >= CHUNK_SIZE) continue;
                nidx = (int) VIS_CELL(nx, ny, nz);
                if (solid[nidx] || comp[nidx] != VIS_SOLID16) continue;
                comp[nidx] = (unsigned short) ncomps;
                stack[top++] = nidx;
            }
        }
        ncomps++;
    }

    free(solid);
    free(stack);
    return ncomps;
}

VisibilitySnapshot *visibility_build(const Map *map, int p, int q,
                                     uint64_t revision)
{
    VisibilitySnapshot *snapshot;
    unsigned short *comp;
    int ncomps;
    int side;
    static const int side_x[VIS_SIDES] = {0, CHUNK_SIZE - 1, -1, -1};
    static const int side_z[VIS_SIDES] = {-1, -1, 0, CHUNK_SIZE - 1};

    comp = (unsigned short *) malloc(VIS_N * sizeof(unsigned short));
    if (!comp) {
        return NULL;
    }
    ncomps = vis_label_components(map, p, q, comp);
    if (ncomps < 0) {
        free(comp);
        return NULL;
    }
    snapshot = (VisibilitySnapshot *) calloc(1, sizeof(VisibilitySnapshot));
    if (!snapshot) {
        free(comp);
        return NULL;
    }
    snapshot->p = p;
    snapshot->q = q;
    snapshot->revision = revision;
    snapshot->ncomps = ncomps;

    /* Persist the labels compactly: one byte per voxel unless the chunk has
     * an unusual number of pockets; then fall back to two bytes. */
    if (ncomps <= (int) VIS_MAX8) {
        unsigned char *packed = (unsigned char *) malloc(VIS_N);
        unsigned k;
        if (!packed) {
            free(comp);
            visibility_snapshot_free(snapshot);
            return NULL;
        }
        for (k = 0; k < VIS_N; k++) {
            packed[k] = comp[k] == VIS_SOLID16 ?
                VIS_SOLID8 : (unsigned char) comp[k];
        }
        snapshot->wide = 0;
        snapshot->comp8 = packed;
    }
    else {
        snapshot->wide = 1;
        snapshot->comp16 = comp;
        comp = NULL;
    }

    /* Build the per-side, per-component boundary cell lists.  A boundary
     * cell participates only in the side it lies on; crossing to a chunk
     * neighbour is always a same-world-position cell match. */
    for (side = 0; side < VIS_SIDES; side++) {
        int *offset = (int *) calloc((size_t) ncomps + 1, sizeof(int));
        int *cursor;
        int *cells;
        int total = 0;
        int solid = vis_snapshot_solid(snapshot);
        int x, y, z, i;
        if (!offset) {
            visibility_snapshot_free(snapshot);
            return NULL;
        }
        if (side < 2) {
            x = side_x[side];
            for (y = 0; y < VIS_HEIGHT; y++) {
                for (z = 0; z < CHUNK_SIZE; z++) {
                    int c = vis_snapshot_label(snapshot, (int) VIS_CELL(x, y, z));
                    if (c != solid) {
                        offset[c + 1]++;
                    }
                }
            }
        }
        else {
            z = side_z[side];
            for (y = 0; y < VIS_HEIGHT; y++) {
                for (x = 0; x < CHUNK_SIZE; x++) {
                    int c = vis_snapshot_label(snapshot, (int) VIS_CELL(x, y, z));
                    if (c != solid) {
                        offset[c + 1]++;
                    }
                }
            }
        }
        for (i = 1; i <= ncomps; i++) {
            offset[i] += offset[i - 1];
        }
        total = offset[ncomps];
        cells = (int *) malloc((size_t) (total ? total : 1) * sizeof(int));
        cursor = (int *) malloc(((size_t) ncomps + 1) * sizeof(int));
        if (!cells || !cursor) {
            free(offset);
            free(cells);
            free(cursor);
            visibility_snapshot_free(snapshot);
            return NULL;
        }
        memcpy(cursor, offset, ((size_t) ncomps + 1) * sizeof(int));
        if (side < 2) {
            x = side_x[side];
            for (y = 0; y < VIS_HEIGHT; y++) {
                for (z = 0; z < CHUNK_SIZE; z++) {
                    int cell = (int) VIS_CELL(x, y, z);
                    int c = vis_snapshot_label(snapshot, cell);
                    if (c != solid) {
                        cells[cursor[c]++] = cell;
                    }
                }
            }
        }
        else {
            z = side_z[side];
            for (y = 0; y < VIS_HEIGHT; y++) {
                for (x = 0; x < CHUNK_SIZE; x++) {
                    int cell = (int) VIS_CELL(x, y, z);
                    int c = vis_snapshot_label(snapshot, cell);
                    if (c != solid) {
                        cells[cursor[c]++] = cell;
                    }
                }
            }
        }
        free(cursor);
        snapshot->side_offset[side] = offset;
        snapshot->side_cells[side] = cells;
    }
    free(comp);
    return snapshot;
}

int visibility_publish(Visibility *scene, VisibilitySnapshot *snapshot) {
    int index;
    if (!scene || !snapshot) {
        visibility_snapshot_free(snapshot);
        return 0;
    }
    index = vis_entry_find(scene, snapshot->p, snapshot->q);
    if (index < 0 || scene->entries[index].revision != snapshot->revision) {
        visibility_snapshot_free(snapshot);
        return 0;
    }
    visibility_snapshot_free(scene->entries[index].published);
    scene->entries[index].published = snapshot;
    return 1;
}

/* ------------------------------------------------------------------ */
/* camera query                                                        */
/* ------------------------------------------------------------------ */

typedef struct {
    uint64_t *keys;
    int *vals;
    size_t mask;
} VisHash;

static uint64_t vis_key(int p, int q) {
    return ((uint64_t) (uint32_t) p << 32) | (uint64_t) (uint32_t) q;
}

static size_t vis_mix(uint64_t key) {
    key ^= key >> 33;
    key *= 0xff51afd7ed558ccdULL;
    key ^= key >> 33;
    key *= 0xc4ceb9fe1a85ec53ULL;
    key ^= key >> 33;
    return (size_t) key;
}

static int vis_hash_init(VisHash *hash, size_t hint) {
    size_t size = 16;
    size_t i;
    while (size < hint * 2) {
        size <<= 1;
    }
    hash->keys = (uint64_t *) malloc(size * sizeof(uint64_t));
    hash->vals = (int *) malloc(size * sizeof(int));
    if (!hash->keys || !hash->vals) {
        free(hash->keys);
        free(hash->vals);
        hash->keys = NULL;
        hash->vals = NULL;
        return 0;
    }
    hash->mask = size - 1;
    for (i = 0; i < size; i++) {
        hash->vals[i] = -1;
    }
    return 1;
}

static void vis_hash_free(VisHash *hash) {
    free(hash->keys);
    free(hash->vals);
}

static void vis_hash_put(VisHash *hash, int p, int q, int value) {
    uint64_t key;
    size_t slot;
    if (!hash->vals) {
        return;
    }
    key = vis_key(p, q);
    slot = vis_mix(key) & hash->mask;
    while (hash->vals[slot] >= 0) {
        if (hash->keys[slot] == key) {
            hash->vals[slot] = value;
            return;
        }
        slot = (slot + 1) & hash->mask;
    }
    hash->keys[slot] = key;
    hash->vals[slot] = value;
}

static int vis_hash_get(const VisHash *hash, int p, int q) {
    uint64_t key;
    size_t slot;
    if (!hash->vals) {
        return -1;
    }
    key = vis_key(p, q);
    slot = vis_mix(key) & hash->mask;
    while (hash->vals[slot] >= 0) {
        if (hash->keys[slot] == key) {
            return hash->vals[slot];
        }
        slot = (slot + 1) & hash->mask;
    }
    return -1;
}

/* A component reach state: entry index in the scene plus component id. */
typedef struct {
    int entry;
    int comp;
} VisNode;

static int vis_push(VisNode **queue, size_t *count, size_t *cap,
                    int entry, int comp)
{
    if (*count == *cap) {
        size_t next = *cap ? *cap * 2 : 128;
        VisNode *grown = (VisNode *) realloc(*queue, next * sizeof(VisNode));
        if (!grown) {
            return 0;
        }
        *queue = grown;
        *cap = next;
    }
    (*queue)[*count].entry = entry;
    (*queue)[*count].comp = comp;
    (*count)++;
    return 1;
}

static unsigned char *vis_bitset(size_t n) {
    return (unsigned char *) calloc(n / 8 + 1, 1);
}

static int vis_bitset_test(const unsigned char *bits, int bit) {
    return (bits[bit >> 3] >> (bit & 7)) & 1;
}

static void vis_bitset_set(unsigned char *bits, int bit) {
    bits[bit >> 3] |= (unsigned char) (1u << (bit & 7));
}

void visibility_collect(const Visibility *scene, const VisibilityChunk *chunks,
                        size_t count, int x, int y, int z,
                        unsigned char *visible)
{
    VisHash input;
    int *entry_of_input = NULL;
    unsigned char **visited = NULL;
    int *needed = NULL;
    VisNode *queue = NULL;
    size_t qhead = 0, qcount = 0, qcap = 0;
    size_t i;
    int cp, cq, cam_entry = -1, cam_input = -1, cam_comp;
    int ok = 1;

    if (!visible) {
        return;
    }
    /* Conservative default: every original candidate is kept. */
    for (i = 0; i < count; i++) {
        visible[i] = chunks && chunks[i].candidate ? 1 : 0;
    }
    if (!scene || !chunks || count == 0) {
        return;
    }
    if (y < 0 || y >= VIS_HEIGHT) {
        return;
    }
    if (!vis_hash_init(&input, count)) {
        vis_hash_free(&input);
        return;
    }
    entry_of_input = (int *) malloc(count * sizeof(int));
    visited = (unsigned char **) calloc(scene->count ? scene->count : 1,
                                        sizeof(unsigned char *));
    needed = (int *) calloc(scene->count ? scene->count : 1, sizeof(int));
    if (!entry_of_input || !visited || !needed) {
        ok = 0;
        goto done;
    }

    for (i = 0; i < count; i++) {
        int found = vis_entry_find(scene, chunks[i].p, chunks[i].q);
        if (found < 0 || !scene->entries[found].published) {
            /* A loaded chunk without a valid snapshot: fall back. */
            ok = 0;
            goto done;
        }
        vis_hash_put(&input, chunks[i].p, chunks[i].q, (int) i);
        entry_of_input[i] = found;
    }

    cp = vis_floor_div(x, CHUNK_SIZE);
    cq = vis_floor_div(z, CHUNK_SIZE);
    cam_input = vis_hash_get(&input, cp, cq);
    if (cam_input < 0) {
        /* Camera chunk is not loaded. */
        ok = 0;
        goto done;
    }
    cam_entry = entry_of_input[cam_input];
    {
        const VisibilitySnapshot *cam_snap =
            scene->entries[cam_entry].published;
        cam_comp = vis_snapshot_label(cam_snap,
            (int) VIS_CELL(x - cp * CHUNK_SIZE, y, z - cq * CHUNK_SIZE));
        if (cam_comp == vis_snapshot_solid(cam_snap)) {
            /* Camera is inside a solid cell. */
            ok = 0;
            goto done;
        }
    }

    visited[cam_entry] = vis_bitset(
        (size_t) scene->entries[cam_entry].published->ncomps);
    if (!visited[cam_entry]) {
        ok = 0;
        goto done;
    }
    if (!vis_push(&queue, &qcount, &qcap, cam_entry, cam_comp)) {
        ok = 0;
        goto done;
    }
    vis_bitset_set(visited[cam_entry], cam_comp);
    needed[cam_entry] = 1;

    while (qhead < qcount) {
        VisNode node = queue[qhead++];
        const VisibilitySnapshot *snap =
            scene->entries[node.entry].published;
        int side;
        for (side = 0; side < VIS_SIDES; side++) {
            int np = snap->p;
            int nq = snap->q;
            int begin, end, k;
            if (side == 0) np--;
            else if (side == 1) np++;
            else if (side == 2) nq--;
            else nq++;
            begin = snap->side_offset[side][node.comp];
            end = snap->side_offset[side][node.comp + 1];
            for (k = begin; k < end; k++) {
                int cell = snap->side_cells[side][k];
                int lx = VIS_CELL_X(cell);
                int ly = VIS_CELL_Y(cell);
                int lz = VIS_CELL_Z(cell);
                int nx, nz;
                int ni, neighbor_entry, label;
                const VisibilitySnapshot *neighbor;
                if (side == 0) { nx = CHUNK_SIZE - 1; nz = lz; }
                else if (side == 1) { nx = 0; nz = lz; }
                else if (side == 2) { nx = lx; nz = CHUNK_SIZE - 1; }
                else { nx = lx; nz = 0; }
                ni = vis_hash_get(&input, np, nq);
                if (ni < 0) {
                    /* Chunk not loaded: never a bridge. */
                    continue;
                }
                neighbor_entry = entry_of_input[ni];
                neighbor = scene->entries[neighbor_entry].published;
                label = vis_snapshot_label(neighbor,
                    (int) VIS_CELL(nx, ly, nz));
                if (label == vis_snapshot_solid(neighbor)) {
                    /* Opaque neighbour across a side boundary: drawn, not
                     * crossed. */
                    needed[neighbor_entry] = 1;
                    continue;
                }
                if (!visited[neighbor_entry]) {
                    visited[neighbor_entry] = vis_bitset(
                        (size_t) neighbor->ncomps);
                    if (!visited[neighbor_entry]) {
                        ok = 0;
                        goto done;
                    }
                }
                if (vis_bitset_test(visited[neighbor_entry], label)) {
                    continue;
                }
                vis_bitset_set(visited[neighbor_entry], label);
                needed[neighbor_entry] = 1;
                if (!vis_push(&queue, &qcount, &qcap,
                              neighbor_entry, label))
                {
                    ok = 0;
                    goto done;
                }
            }
        }
    }

    for (i = 0; i < count; i++) {
        visible[i] = chunks[i].candidate && needed[entry_of_input[i]] ? 1 : 0;
    }

done:
    if (!ok) {
        for (i = 0; i < count; i++) {
            visible[i] = chunks[i].candidate ? 1 : 0;
        }
    }
    if (visited) {
        size_t n = scene->count;
        for (i = 0; i < n; i++) {
            free(visited[i]);
        }
    }
    free(visited);
    free(needed);
    free(entry_of_input);
    free(queue);
    vis_hash_free(&input);
}

/* ------------------------------------------------------------------ */
/* production integration                                              */
/* ------------------------------------------------------------------ */

static Visibility *g_visibility = NULL;

Visibility *visibility_global(void) {
    if (!g_visibility) {
        g_visibility = visibility_create();
    }
    return g_visibility;
}

void visibility_global_reset(void) {
    visibility_destroy(g_visibility);
    g_visibility = NULL;
}

void visibility_global_restart(void) {
    /* Drop every published snapshot while keeping the monotonic ticket
     * sequence, so a removed/reloaded coordinate can never accept an old
     * worker result from before the restart. */
    Visibility *scene = visibility_global();
    size_t i;
    for (i = 0; i < scene->count; i++) {
        visibility_snapshot_free(scene->entries[i].published);
    }
    scene->count = 0;
}

uint64_t visibility_begin(Visibility *scene, int p, int q) {
    uint64_t ticket = visibility_ticket(scene);
    visibility_invalidate(scene, p, q, ticket);
    return ticket;
}

uint64_t visibility_arm(Visibility *scene, int p, int q) {
    /* Dispatch a rebuild without dropping the currently published snapshot:
     * no voxel changed, and the old snapshot keeps the render filter useful
     * until the new one (or the next edit) arrives.  The revision bump still
     * makes every in-flight result from an earlier ticket stale. */
    int index = vis_entry_ensure(scene, p, q);
    uint64_t ticket = visibility_ticket(scene);
    if (index >= 0) {
        scene->entries[index].revision = ticket;
    }
    return ticket;
}

int visibility_valid(const Visibility *scene, int p, int q, uint64_t ticket) {
    int index;
    if (!scene) {
        return 0;
    }
    index = vis_entry_find(scene, p, q);
    return index >= 0 && scene->entries[index].revision == ticket;
}

int visibility_commit(Visibility *scene, const Map *map,
                      int p, int q, uint64_t ticket)
{
    VisibilitySnapshot *snapshot = visibility_build(map, p, q, ticket);
    return visibility_publish(scene, snapshot);
}
