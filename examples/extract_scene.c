// Example: extract one playable character from a multi-character scene and
// evaluate its skinned mesh before and after the extraction.
#include "ufbx.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

int main(int argc, char **argv)
{
	const char *path = argc > 1 ? argv[1] : "data/maya_instanced_skin_7700_ascii.fbx";
	const char *node_name = argc > 2 ? argv[2] : "pCube1";

	ufbx_error error;
	ufbx_scene *scene = ufbx_load_file(path, NULL, &error);
	if (!scene) {
		fprintf(stderr, "failed to load %s: %s\n", path, error.description.data);
		return 1;
	}

	printf("source: %zu nodes, %zu meshes, %zu elements\n",
		scene->nodes.count, scene->meshes.count, scene->elements.count);

	ufbx_node *node = ufbx_find_node(scene, node_name);
	if (!node) {
		fprintf(stderr, "node '%s' not found in %s\n", node_name, path);
		ufbx_free_scene(scene);
		return 1;
	}
	uint32_t selected[1] = { node->typed_id };

	ufbx_extract_map map;
	ufbx_scene *sub = ufbx_extract_scene(scene, selected, 1, NULL, &map, &error);
	if (!sub) {
		fprintf(stderr, "extraction failed: %s\n", error.description.data);
		ufbx_free_scene(scene);
		return 1;
	}

	printf("extracted: %zu nodes, %zu meshes, %zu elements\n",
		sub->nodes.count, sub->meshes.count, sub->elements.count);
	for (size_t i = 0; i < sub->nodes.count; i++) {
		printf("  node[%zu] %s (depth %u)\n", i,
			sub->nodes.data[i]->name.length ? sub->nodes.data[i]->name.data : "<root>",
			sub->nodes.data[i]->node_depth);
	}
	for (size_t i = 0; i < sub->skin_deformers.count; i++) {
		printf("  skin with %zu clusters\n", sub->skin_deformers.data[i]->clusters.count);
	}

	// Evaluate the source and the sub-scene at a few times and compare the
	// world-space skinned positions of the retained mesh vertices.
	ufbx_evaluate_opts opts = { 0 };
	opts.evaluate_skinning = true;

	const double times[3] = { 0.0, 0.25, 0.5 };
	for (size_t k = 0; k < 3; k++) {
		ufbx_scene *full = ufbx_evaluate_scene(scene, NULL, times[k], &opts, &error);
		ufbx_scene *part = ufbx_evaluate_scene(sub, NULL, times[k], &opts, &error);
		if (!full || !part) {
			fprintf(stderr, "evaluation failed at t=%g\n", times[k]);
			ufbx_free_scene(scene);
			ufbx_free_scene(sub);
			return 1;
		}

		// The extracted scene keeps the mesh at the same mesh typed id order.
		double max_delta = 0.0;
		for (size_t mi = 0; mi < part->meshes.count; mi++) {
			const ufbx_mesh *mesh = part->meshes.data[mi];
			const ufbx_mesh *ref = full->meshes.data[mi];
			size_t n = mesh->num_vertices < ref->num_vertices ? mesh->num_vertices : ref->num_vertices;
			for (size_t v = 0; v < n; v++) {
				ufbx_vec3 a = ref->skinned_position.values.data[v];
				ufbx_vec3 b = mesh->skinned_position.values.data[v];
				double d = fabs(a.x - b.x) + fabs(a.y - b.y) + fabs(a.z - b.z);
				if (d > max_delta) max_delta = d;
			}
		}
		printf("t=%.2f skinned position max delta = %.3g\n", times[k], max_delta);

		ufbx_free_scene(full);
		ufbx_free_scene(part);
	}

	// The source can be released first; the sub-scene retains the immutable
	// payloads it still references.
	ufbx_free_scene(scene);
	ufbx_scene *still_works = ufbx_evaluate_scene(sub, NULL, 0.33, &opts, &error);
	if (!still_works) {
		fprintf(stderr, "post-release evaluation failed: %s\n", error.description.data);
		ufbx_free_scene(sub);
		return 1;
	}
	printf("after releasing the source, %zu nodes still evaluate\n", still_works->nodes.count);
	ufbx_free_scene(still_works);
	ufbx_free_scene(sub);
	return 0;
}
