// Extract a single playable character from a multi-character FBX scene.
//
// Loads `data/maya_instanced_skin_7700_ascii.fbx` (one shared skinned mesh
// instanced by two characters, with keyframed animation), extracts the subtree
// rooted at one mesh instance, evaluates both the original and the extracted
// scene, and prints the node counts plus observed skinned vertices.

#include "ufbx.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

static ufbx_node *find_character_root(ufbx_scene *scene)
{
	// Pick the first mesh node together with its parent chain.
	for (size_t i = 0; i < scene->nodes.count; i++) {
		ufbx_node *node = scene->nodes.data[i];
		if (node->mesh) return node;
	}
	return NULL;
}

static int evaluate_and_report(const char *label, ufbx_scene *scene, ufbx_error *error)
{
	ufbx_evaluate_opts opts = { 0 };
	opts.evaluate_skinning = true;

	// Evaluate at a handful of (out of order) times.
	static const double times[] = { 0.0, 0.35, 0.1, 0.6 };
	printf("%s: %zu nodes, %zu meshes, %zu skin clusters\n",
		label, scene->nodes.count, scene->meshes.count, scene->skin_clusters.count);

	for (size_t t = 0; t < sizeof(times) / sizeof(times[0]); t++) {
		ufbx_scene *evaluated = ufbx_evaluate_scene(scene, NULL, times[t], &opts, error);
		if (!evaluated) {
			fprintf(stderr, "evaluate failed: %s\n", error->description.data);
			return 1;
		}

		double sum = 0.0;
		size_t observed = 0;
		for (size_t m = 0; m < evaluated->meshes.count; m++) {
			ufbx_mesh *mesh = evaluated->meshes.data[m];
			if (!mesh->skinned_position.exists) continue;
			for (size_t i = 0; i < mesh->num_indices; i++) {
				ufbx_vec3 p = ufbx_get_vertex_vec3(&mesh->skinned_position, i);
				if (!isfinite(p.x) || !isfinite(p.y) || !isfinite(p.z)) continue;
				sum += p.x + 2.0 * p.y + 3.0 * p.z;
				observed++;
			}
		}
		printf("  t=%.3f observed=%zu checksum=%.6f", times[t], observed, sum);
		// Also show the animated local transform of the extracted root.
		ufbx_node *root = scene->root_node;
		if (root && root->children.count > 0) {
			ufbx_node *first = root->children.data[0];
			ufbx_transform tr = ufbx_evaluate_transform(scene->anim, first, times[t]);
			printf(" %s=(%.3f, %.3f, %.3f)", first->name.data, tr.translation.x, tr.translation.y, tr.translation.z);
		}
		printf("\n");
		ufbx_free_scene(evaluated);
	}
	return 0;
}

int main(void)
{
	ufbx_error error;
	ufbx_scene *source = ufbx_load_file("data/maya_instanced_skin_7700_ascii.fbx", NULL, &error);
	if (!source) {
		fprintf(stderr, "load failed: %s\n", error.description.data);
		return 1;
	}

	ufbx_node *character_root = find_character_root(source);
	if (!character_root) {
		fprintf(stderr, "no character found\n");
		ufbx_free_scene(source);
		return 1;
	}
	printf("character root: %s (typed id %u)\n", character_root->name.data, character_root->typed_id);

	uint32_t node_id = character_root->typed_id;
	ufbx_extract_map map = { 0 };
	ufbx_scene *extracted = ufbx_extract_scene(source, &node_id, 1, NULL, &map, &error);
	if (!extracted) {
		fprintf(stderr, "extract failed: %s\n", error.description.data);
		ufbx_free_scene(source);
		return 1;
	}

	printf("source:  %zu nodes, %zu elements\n", source->nodes.count, source->elements.count);
	printf("result:  %zu nodes, %zu elements\n", extracted->nodes.count, extracted->elements.count);

	uint32_t root_elem = source->root_node->element_id;
	printf("root element mapping: %s\n", map.element_ids.data[root_elem] != UINT32_MAX ? "retained" : "dropped");

	if (evaluate_and_report("source", source, &error)) {
		ufbx_free_scene(extracted);
		ufbx_free_scene(source);
		return 1;
	}
	if (evaluate_and_report("extract", extracted, &error)) {
		ufbx_free_scene(extracted);
		ufbx_free_scene(source);
		return 1;
	}

	// The extracted scene owns its own animation and can be evaluated after the
	// source is released.
	ufbx_free_scene(source);
	ufbx_scene *still_valid = ufbx_evaluate_scene(extracted, NULL, 0.25, NULL, &error);
	if (!still_valid) {
		fprintf(stderr, "post-free evaluate failed: %s\n", error.description.data);
		ufbx_free_scene(extracted);
		return 1;
	}
	printf("evaluated extracted scene after freeing source: %zu meshes\n", still_valid->meshes.count);
	ufbx_free_scene(still_valid);
	ufbx_free_scene(extracted);

	printf("EXTRACT_SCENE_EXAMPLE_OK\n");
	return 0;
}
