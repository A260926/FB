#include <stdio.h>
#include <stdlib.h>

#include "visibility.h"
#include "map.h"
#include "config.h"
#include "item.h"

/*
 * Three closed corridors in consecutive chunks (p = 0, 1, 2) at y = 20,
 * z = 16.  The corridor is air inside each chunk, but the chunk boundaries
 * hold solid door cells.  The camera sits in the first corridor.
 *
 * The demo prints the candidate chunks twice: once with the doors closed
 * (only the camera's corridor is reachable) and once after carving the two
 * doors (all three corridors become reachable).
 */

#define PCOUNT 3
#define CORRIDOR_Y 20
#define CORRIDOR_Z 16
#define DOOR_X (CHUNK_SIZE - 1)

static Map maps[PCOUNT];

static void fill_chunk(Map *map, int p) {
    int x, y, z;
    for (x = 0; x < CHUNK_SIZE; x++) {
        for (y = 0; y < CHUNK_SIZE; y++) {
            for (z = 0; z < CHUNK_SIZE; z++) {
                map_set(map, p * CHUNK_SIZE + x, y, z, STONE);
            }
        }
    }
    for (x = 0; x < CHUNK_SIZE; x++) {
        map_set(map, p * CHUNK_SIZE + x, CORRIDOR_Y, CORRIDOR_Z, EMPTY);
    }
}

static void close_doors(void) {
    int p;
    for (p = 0; p < PCOUNT; p++) {
        int boundary = p == PCOUNT - 1 ? 0 : 1;
        if (!boundary) {
            continue;
        }
        map_set(&maps[p], p * CHUNK_SIZE + DOOR_X, CORRIDOR_Y,
                CORRIDOR_Z, STONE);
        map_set(&maps[p + 1], (p + 1) * CHUNK_SIZE, CORRIDOR_Y,
                CORRIDOR_Z, STONE);
    }
}

static void open_doors(void) {
    int p;
    for (p = 0; p < PCOUNT - 1; p++) {
        map_set(&maps[p], p * CHUNK_SIZE + DOOR_X, CORRIDOR_Y,
                CORRIDOR_Z, EMPTY);
        map_set(&maps[p + 1], (p + 1) * CHUNK_SIZE, CORRIDOR_Y,
                CORRIDOR_Z, EMPTY);
    }
}

static const char *status(int value) {
    return value ? "drawn" : "culled";
}

int main(void) {
    FILE *out;
    Visibility *scene = visibility_create();
    VisibilityChunk chunks[PCOUNT];
    unsigned char visible[PCOUNT];
    uint64_t tickets[PCOUNT];
    int p;

    if (!scene) {
        return 1;
    }
    for (p = 0; p < PCOUNT; p++) {
        map_alloc(&maps[p], p * CHUNK_SIZE - 1, 0, -1, 0x7fff);
        fill_chunk(&maps[p], p);
        chunks[p].p = p;
        chunks[p].q = 0;
        chunks[p].candidate = 1;
    }
    close_doors();

    /* Publish one snapshot per loaded chunk, bound to its ticket. */
    for (p = 0; p < PCOUNT; p++) {
        tickets[p] = visibility_ticket(scene);
        visibility_invalidate(scene, p, 0, tickets[p]);
        if (!visibility_publish(scene, visibility_build(&maps[p], p, 0,
                tickets[p])))
        {
            return 2;
        }
    }

    out = fopen(".task-build/visibility.txt", "w");
    if (!out) {
        return 3;
    }

    visibility_collect(scene, chunks, PCOUNT,
        CHUNK_SIZE / 2, CORRIDOR_Y, CORRIDOR_Z, visible);
    fprintf(out, "doors closed\n");
    for (p = 0; p < PCOUNT; p++) {
        fprintf(out, "before chunk p=%d q=0 candidate=1 %s\n",
                p, status(visible[p]));
    }

    /* Open the doors and republish the affected chunks.  This is what an
     * edit does through visibility_begin + visibility_commit. */
    open_doors();
    for (p = 0; p < PCOUNT; p++) {
        tickets[p] = visibility_ticket(scene);
        visibility_invalidate(scene, p, 0, tickets[p]);
        visibility_publish(scene, visibility_build(&maps[p], p, 0,
            tickets[p]));
    }

    visibility_collect(scene, chunks, PCOUNT,
        CHUNK_SIZE / 2, CORRIDOR_Y, CORRIDOR_Z, visible);
    fprintf(out, "doors open\n");
    for (p = 0; p < PCOUNT; p++) {
        fprintf(out, "after chunk p=%d q=0 candidate=1 %s\n",
                p, status(visible[p]));
    }
    fclose(out);

    for (p = 0; p < PCOUNT; p++) {
        map_free(&maps[p]);
    }
    visibility_destroy(scene);
    return 0;
}
