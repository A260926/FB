//
//  mesh.h
//  c-ray
//
//  Created by Valtteri Koskivuori on 27/04/2017.
//  Copyright © 2017-2025 Valtteri Koskivuori. All rights reserved.
//

#pragma once

#include <v.h>
#include <c-ray/c-ray.h>
#include <datatypes/poly.h>
#include <common/vector.h>
#include <accelerators/normal_cone.h>

struct world;

struct mesh {
	struct vertex_buffer vbuf;
	struct poly *polygons;
	struct bvh *bvh;
	// Geometry-level conservative normal cones, shared across every instance
	// of this mesh regardless of the material set bound to them.
	struct normal_cone *cones;
	// One binding-dependent culling summary per material set.  The BLAS, its
	// node layout and primitive order stay shared; only these summaries are
	// per set.  A NULL entry means "no culling" until the scene is synced.
	struct sidedness_summary **summaries;
	size_t summary_count;
	float surface_area;
	char *name;
	float rayOffset;
};

void mesh_free(struct mesh *mesh);

// Ensures geometry cones exist for every finalized mesh and (re)builds the
// per-material-set culling summaries.  Called at edit/render sync points, never
// per ray, so concurrent read-only traversals never mutate the scene.
void scene_sync_sidedness(struct world *scene);

// Drops every cached summary so the next sync rebuilds them.  Used when slot
// sidedness changes, material slots are added or a set is rebound.
void scene_invalidate_sidedness(struct world *scene);
