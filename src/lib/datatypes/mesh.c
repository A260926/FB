//
//  mesh.c
//  c-ray
//
//  Created by Valtteri Koskivuori on 27/04/2017.
//  Copyright © 2017-2025 Valtteri Koskivuori. All rights reserved.
//

#include "../../includes.h"
#include "mesh.h"

#include <accelerators/bvh.h>
#include <common/vector.h>
#include <datatypes/scene.h>
#include <nodes/bsdfnode.h>

void mesh_free(struct mesh *mesh) {
	if (mesh) {
		free(mesh->name);
		v_arr_free(mesh->polygons);
		destroy_bvh(mesh->bvh);
		normal_cone_destroy(mesh->cones);
		for (size_t i = 0; i < mesh->summary_count; ++i)
			sidedness_summary_destroy(mesh->summaries[i]);
		free(mesh->summaries);
		vertex_buf_free(&mesh->vbuf);
	}
}

void scene_invalidate_sidedness(struct world *scene) {
	if (!scene) return;
	for (size_t m = 0; m < v_arr_len(scene->meshes); ++m) {
		struct mesh *mesh = &scene->meshes[m];
		for (size_t s = 0; s < mesh->summary_count; ++s) {
			sidedness_summary_destroy(mesh->summaries[s]);
			mesh->summaries[s] = NULL;
		}
	}
}

void scene_sync_sidedness(struct world *scene) {
	if (!scene) return;
	const size_t set_count = v_arr_len(scene->shader_buffers);
	for (size_t m = 0; m < v_arr_len(scene->meshes); ++m) {
		struct mesh *mesh = &scene->meshes[m];
		if (!mesh->bvh) continue;
		// Geometry cones depend only on the shared BLAS and the winding of
		// the triangles, so they are built once per finalized mesh.
		if (!mesh->cones)
			mesh->cones = normal_cone_build(mesh, mesh->bvh);
		if (!mesh->cones) continue;

		if (mesh->summary_count != set_count) {
			struct sidedness_summary **grown = calloc(set_count ? set_count : 1, sizeof(*grown));
			if (!grown) continue;
			for (size_t s = 0; s < mesh->summary_count && s < set_count; ++s)
				grown[s] = mesh->summaries[s];
			free(mesh->summaries);
			mesh->summaries = grown;
			mesh->summary_count = set_count;
		}

		for (size_t s = 0; s < set_count; ++s) {
			if (mesh->summaries[s]) continue; // Still valid for this binding.
			struct bsdf_buffer *buf = &scene->shader_buffers[s];
			mesh->summaries[s] = sidedness_summary_build(
				mesh, mesh->bvh, mesh->cones,
				buf->double_sided, v_arr_len(buf->double_sided));
		}
	}
}
