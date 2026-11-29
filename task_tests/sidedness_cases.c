//
//  sidedness_cases.c
//  c-ray
//
//  Regression coverage for per-slot triangle sidedness and the conservative
//  normal-cone culling.  No main(): task_support/driver.c drives these cases.
//

#include "task_support/check.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <float.h>

#include <v.h>
#include <c-ray/c-ray.h>
#include <common/vector.h>
#include <common/transforms.h>
#include <datatypes/scene.h>
#include <datatypes/mesh.h>
#include <datatypes/poly.h>
#include <datatypes/lightray.h>
#include <datatypes/hitrecord.h>
#include <datatypes/camera.h>
#include <nodes/bsdfnode.h>
#include <renderer/instance.h>
#include <renderer/renderer.h>
#include <renderer/pathtrace.h>
#include <renderer/samplers/sampler.h>
#include <accelerators/bvh.h>
#include <accelerators/normal_cone.h>
#include <protocol/protocol.h>
#include <common/node_parse.h>
#include <common/vendored/cJSON.h>

// ---------------------------------------------------------------------------
// Small construction helpers
// ---------------------------------------------------------------------------

static struct cr_color_node *constant_color(float r, float g, float b) {
	struct cr_color_node *n = calloc(1, sizeof(*n));
	n->type = cr_cn_constant;
	n->arg.constant = (struct cr_color){ r, g, b, 1.0f };
	return n;
}

static struct cr_value_node *constant_value(double v) {
	struct cr_value_node *n = calloc(1, sizeof(*n));
	n->type = cr_vn_constant;
	n->arg.constant = v;
	return n;
}

static struct cr_shader_node *emissive_desc(float r, float g, float b) {
	struct cr_shader_node *n = calloc(1, sizeof(*n));
	n->type = cr_bsdf_emissive;
	n->arg.emissive.color = constant_color(r, g, b);
	n->arg.emissive.strength = constant_value(1.0);
	return n;
}

static struct cr_shader_node *diffuse_desc(float r, float g, float b) {
	struct cr_shader_node *n = calloc(1, sizeof(*n));
	n->type = cr_bsdf_diffuse;
	n->arg.diffuse.color = constant_color(r, g, b);
	return n;
}

static void desc_free(struct cr_shader_node *n) {
	cr_shader_node_free(n);
}

static void sync_scene(struct world *w) {
	v_threadpool_wait(w->bg_worker);
	update_toplevel_bvh(w);
}

static struct poly make_poly(int a, int b, int c, unsigned mat) {
	struct poly p = {0};
	p.vertexIndex[0] = a;
	p.vertexIndex[1] = b;
	p.vertexIndex[2] = c;
	p.textureIndex[0] = p.textureIndex[1] = p.textureIndex[2] = -1;
	p.normalIndex[0] = p.normalIndex[1] = p.normalIndex[2] = -1;
	p.materialIndex = mat;
	return p;
}

// Builds a finalized mesh directly (the same low-level route as baseline.c).
static struct mesh make_mesh(const struct vector *verts, size_t nv,
                              const struct poly *polys, size_t np,
                              const struct vector *normals, size_t nn) {
	struct mesh m = {0};
	v_arr_add_n(m.vbuf.vertices, verts, nv);
	if (normals && nn) v_arr_add_n(m.vbuf.normals, normals, nn);
	v_arr_add_n(m.polygons, polys, np);
	m.bvh = build_mesh_bvh(&m);
	m.cones = normal_cone_build(&m, m.bvh);
	return m;
}

static void identity_mtx(float m[4][4]) {
	memset(m, 0, sizeof(float) * 16);
	m[0][0] = m[1][1] = m[2][2] = m[3][3] = 1.0f;
}

// A 4096-triangle, coplanar, same-winding grid in the XY plane at z = 0.
static struct mesh make_grid_4096(void) {
	const size_t cols = 64, rows = 32; // 64*32 cells * 2 tris = 4096
	struct mesh m = {0};
	for (size_t y = 0; y <= rows; ++y)
		for (size_t x = 0; x <= cols; ++x)
			v_arr_add(m.vbuf.vertices, ((struct vector){
				(float)x - cols * 0.5f, (float)y - rows * 0.5f, 0.0f }));
	for (size_t y = 0; y < rows; ++y) {
		for (size_t x = 0; x < cols; ++x) {
			size_t a = y * (cols + 1) + x, b = a + 1, c = a + cols + 1, d = c + 1;
			v_arr_add(m.polygons, make_poly((int)a, (int)b, (int)d, 0));
			v_arr_add(m.polygons, make_poly((int)a, (int)d, (int)c, 0));
		}
	}
	m.bvh = build_mesh_bvh(&m);
	m.cones = normal_cone_build(&m, m.bvh);
	return m;
}

// ---------------------------------------------------------------------------
// Independent world-space reference traversal
// ---------------------------------------------------------------------------

struct ref_hit {
	bool hit;
	bool front;
	size_t inst;
	size_t poly;
	float u, v, t;
	struct vector point;
};

// Reference Möller-Trumbore in world space, with the exact spec side rule:
// dot(cross(P1-P0, P2-P0), ray.direction) < 0 is the geometric front face.
static bool ref_triangle(const struct lightRay *ray, const struct vector p[3],
                         bool single_sided, struct ref_hit *out) {
	const struct vector e1 = vec_sub(p[1], p[0]);
	const struct vector e2 = vec_sub(p[2], p[0]);
	const struct vector n = vec_cross(e1, e2);
	const float side = vec_dot(n, ray->direction);
	const bool front = side < 0.0f;
	if (single_sided && !front) return false;

	struct vector h = vec_cross(ray->direction, e2);
	float a = vec_dot(e1, h);
	if (fabsf(a) <= 1e-10f) return false;
	float f = 1.0f / a;
	struct vector s = vec_sub(ray->start, p[0]);
	float u = f * vec_dot(s, h);
	if (u < 0.0f || u > 1.0f) return false;
	struct vector q = vec_cross(s, e1);
	float v = f * vec_dot(ray->direction, q);
	if (v < 0.0f || u + v > 1.0f) return false;
	float t = f * vec_dot(e2, q);
	if (t <= 0.0f) return false;
	out->hit = true;
	out->front = front;
	out->u = u;
	out->v = v;
	out->t = t;
	out->point = alongRay(ray, t);
	return true;
}

// Brute-force reference over every mesh instance of a scene.
static struct ref_hit reference_trace(const struct world *w, const struct lightRay *ray) {
	struct ref_hit best = {0};
	best.t = FLT_MAX;
	for (size_t i = 0; i < v_arr_len(w->instances); ++i) {
		const struct instance *inst = &w->instances[i];
		if (instance_type(inst) != CR_I_MESH) continue;
		const struct mesh *mesh = &w->meshes[inst->object_idx];
		const struct bsdf_buffer *buf = w->shader_buffers + inst->bbuf_idx;
		for (size_t k = 0; k < v_arr_len(mesh->polygons); ++k) {
			const struct poly *poly = &mesh->polygons[k];
			struct vector wp[3];
			for (int j = 0; j < 3; ++j) {
				wp[j] = mesh->vbuf.vertices[poly->vertexIndex[j]];
				tform_point(&wp[j], inst->composite.A);
			}
			bool single = poly->materialIndex < v_arr_len(buf->double_sided)
				? !buf->double_sided[poly->materialIndex] : false;
			struct ref_hit cand = {0};
			cand.t = FLT_MAX;
			if (ref_triangle(ray, wp, single, &cand) && cand.t < best.t) {
				cand.inst = i;
				cand.poly = k;
				best = cand;
			}
		}
	}
	return best;
}

// Production query plus a matching reference, compared over identity, UV and
// a finite world-space distance window.  Returns 0 on success, 1 on failure.
static int assert_matches_reference(const struct world *w, const struct lightRay *ray) {
	struct hitRecord isect = { .distance = FLT_MAX, .instIndex = -1 };
	bool found = traverse_top_level_bvh(w->instances, w->topLevel, ray, &isect, NULL);
	struct ref_hit ref = reference_trace(w, ray);
	TASK_CHECK(found == ref.hit);
	if (!ref.hit) {
		TASK_CHECK(isect.instIndex < 0);
		return 0;
	}
	TASK_CHECK(isect.instIndex == (int)ref.inst);
	const struct mesh *mesh = &w->meshes[w->instances[ref.inst].object_idx];
	TASK_CHECK(isect.polygon == &mesh->polygons[ref.poly]);
	TASK_CHECK(fabsf(isect.uv.x - ref.u) < 1e-4f);
	TASK_CHECK(fabsf(isect.uv.y - ref.v) < 1e-4f);
	TASK_CHECK(vec_distance_to(isect.hitPoint, ref.point) < 1e-3f);
	return 0;
}

// ---------------------------------------------------------------------------
// cones group
// ---------------------------------------------------------------------------

static int cones_coplanar_valid_with_degenerate(void) {
	struct vector verts[] = {
		{ -1, -1, 0 }, { 1, -1, 0 }, { 0, 1, 0 }, { 5, 5, 5 }
	};
	struct poly polys[] = {
		make_poly(0, 1, 2, 0),
		make_poly(0, 1, 1, 0), // zero-area degenerate face
		make_poly(3, 3, 3, 0), // fully collapsed face
	};
	struct mesh m = make_mesh(verts, 4, polys, 3, NULL, 0);
	TASK_CHECK(m.cones != NULL);
	TASK_CHECK(m.cones[0].valid); // same-oriented coplanar faces always cone up
	TASK_CHECK(m.cones[0].cos_half_angle > 0.999f);
	mesh_free(&m);
	return 0;
}

static int cones_opposite_normals_disabled(void) {
	struct vector verts[] = {
		{ -1, -1, 0 }, { 1, -1, 0 }, { 0, 1, 0 },
		{ 3, -1, 0 }, { 5, -1, 0 }, { 4, 1, 0 },
	};
	struct poly polys[] = {
		make_poly(0, 1, 2, 0), // +Z normal
		make_poly(3, 5, 4, 0), // -Z normal, opposite winding
	};
	struct mesh m = make_mesh(verts, 6, polys, 2, NULL, 0);
	TASK_CHECK(!m.cones[0].valid); // opposite normals must disable the cone

	// Even with a single-sided summary, a disabled cone never culls anything.
	bool double_sided[] = { false };
	struct sidedness_summary *sum = sidedness_summary_build(&m, m.bvh, m.cones, double_sided, 1);
	struct lightRay back = { .start = { 0, 0, -2 }, .direction = { 0, 0, 1 } };
	TASK_CHECK(!sidedness_summary_reject_node(sum, m.cones, 0, &back, false));
	// And the per-triangle test still finds the front-facing triangle among
	// the opposite pair.
	struct mesh *meshes = NULL; v_arr_add(meshes, m);
	struct bsdf_buffer b = {0}; v_arr_add(b.bsdfs, ((const struct bsdfNode *)NULL));
	v_arr_add(b.double_sided, false);
	struct instance *instances = NULL;
	struct instance inst = new_mesh_instance(&meshes, 0, NULL, NULL);
	inst.bbuf = &b;
	v_arr_add(instances, inst);
	meshes[0].summaries = calloc(1, sizeof(void *));
	meshes[0].summaries[0] = sum;
	meshes[0].summary_count = 1;
	struct bvh *top = build_top_level_bvh(instances);
	// Aim through the reversed-winding triangle at x ~ 4: its geometric
	// front faces -Z, so a ray travelling +Z from behind must hit it.
	back = (struct lightRay){ .start = { 4, 0, -2 }, .direction = { 0, 0, 1 } };
	struct hitRecord isect = { .distance = FLT_MAX, .instIndex = -1 };
	TASK_CHECK(traverse_top_level_bvh(instances, top, &back, &isect, NULL));
	TASK_CHECK(isect.polygon == &meshes[0].polygons[1]);
	destroy_bvh(top);
	v_arr_free(instances);
	mesh_free(&meshes[0]);
	v_arr_free(meshes);
	v_arr_free(b.bsdfs);
	v_arr_free(b.double_sided);
	return 0;
}

static int cones_root_reject_4096_stats(void) {
	struct mesh m = make_grid_4096();
	TASK_CHECK(v_arr_len(m.polygons) == 4096);
	TASK_CHECK(m.cones[0].valid);

	bool single[] = { false };
	struct sidedness_summary *sum = sidedness_summary_build(&m, m.bvh, m.cones, single, 1);
	TASK_CHECK(sum->node_all_single[0]);

	struct mesh *meshes = NULL; v_arr_add(meshes, m);
	struct bsdf_buffer b = {0}; v_arr_add(b.bsdfs, ((const struct bsdfNode *)NULL));
	v_arr_add(b.double_sided, false);
	struct instance *instances = NULL;
	struct instance inst = new_mesh_instance(&meshes, 0, NULL, NULL);
	inst.bbuf = &b;
	v_arr_add(instances, inst);
	meshes[0].summaries = calloc(1, sizeof(void *));
	meshes[0].summaries[0] = sum;
	meshes[0].summary_count = 1;
	struct bvh *top = build_top_level_bvh(instances);

	struct lightRay back = { .start = { 0, 0, -3 }, .direction = { 0, 0, 1 } };
	struct hitRecord isect = { .distance = FLT_MAX, .instIndex = -1 };
	struct bvh_query_stats stats = { (size_t)-1, (size_t)-1, (size_t)-1 };
	bool found = traverse_top_level_bvh_stats(instances, top, &back, &isect, NULL, &stats);
	TASK_CHECK(!found);
	TASK_CHECK(stats.triangle_tests == 0);
	TASK_CHECK(stats.node_tests <= 4);
	TASK_CHECK(stats.cone_rejects >= 1);
	TASK_CHECK(isect.instIndex < 0); // rejected candidate did not pollute the record

	// Switching the slot back to double sided immediately restores the hit.
	struct sidedness_summary *ds = sidedness_summary_build(
		&m, m.bvh, m.cones, (bool[]){ true }, 1);
	sidedness_summary_destroy(meshes[0].summaries[0]);
	meshes[0].summaries[0] = ds;
	struct hitRecord again = { .distance = FLT_MAX, .instIndex = -1 };
	TASK_CHECK(traverse_top_level_bvh(instances, top, &back, &again, NULL));
	TASK_CHECK(again.polygon != NULL);

	destroy_bvh(top);
	v_arr_free(instances);
	mesh_free(&meshes[0]);
	v_arr_free(meshes);
	v_arr_free(b.bsdfs);
	v_arr_free(b.double_sided);
	return 0;
}

static int cones_tilted_grazing(void) {
	// A tilted single triangle, rays at grazing angles, checked against the
	// independent world-space reference.
	struct vector verts[] = {
		{ -2, -1, -0.5f }, { 2, -1, 0.5f }, { 0, 2, 0.25f }
	};
	struct poly polys[] = { make_poly(0, 1, 2, 0) };
	struct mesh m = make_mesh(verts, 3, polys, 1, NULL, 0);
	struct world *w = scene_new();
	v_arr_add(w->meshes, m);
	cr_material_set set = cr_scene_new_material_set((struct cr_scene *)w);
	struct cr_shader_node *d = diffuse_desc(0.8f, 0.2f, 0.2f);
	cr_material_set_add((struct cr_scene *)w, set, d);
	cr_material_set_sidedness((struct cr_scene *)w, set, 0, false);
	cr_instance inst = cr_instance_new((struct cr_scene *)w, 0, cr_object_mesh);
	cr_instance_bind_material_set((struct cr_scene *)w, inst, set);
	sync_scene(w);

	for (int k = 0; k < 24; ++k) {
		float ang = -1.2f + 2.4f * k / 23.0f;
		struct lightRay ray = {
			.start = { 4.0f * sinf(ang), 0.3f, 4.0f * cosf(ang) },
			.direction = vec_normalize((struct vector){ -ray.start.x, -ray.start.y, -ray.start.z })
		};
		if (assert_matches_reference(w, &ray)) return 1;
	}
	desc_free(d);
	scene_destroy(w);
	return 0;
}

// ---------------------------------------------------------------------------
// bindings group
// ---------------------------------------------------------------------------

static int bindings_api_validation_defaults(void) {
	TASK_CHECK(!cr_material_set_sidedness(NULL, 0, 0, false));
	struct world *w = scene_new();
	struct cr_scene *s = (struct cr_scene *)w;
	cr_material_set set = cr_scene_new_material_set(s);
	struct cr_shader_node *d = diffuse_desc(1, 1, 1);
	cr_material mat = cr_material_set_add(s, set, d);
	bool value = false;
	// New slots default to double sided.
	TASK_CHECK(cr_material_get_sidedness(s, set, mat, &value) && value);
	TASK_CHECK(cr_material_set_sidedness(s, set, mat, false));
	TASK_CHECK(cr_material_get_sidedness(s, set, mat, &value) && !value);
	// Invalid indices and NULL output leave state untouched and fail.
	TASK_CHECK(!cr_material_set_sidedness(s, -1, mat, true));
	TASK_CHECK(!cr_material_set_sidedness(s, set, 999, true));
	TASK_CHECK(!cr_material_get_sidedness(s, set, mat, NULL));
	TASK_CHECK(cr_material_get_sidedness(s, set, mat, &value) && !value);
	desc_free(d);
	scene_destroy(w);
	return 0;
}

static int bindings_two_instances_different_sets(void) {
	struct vector verts[] = { { -1, -1, 0 }, { 1, -1, 0 }, { 0, 1, 0 } };
	struct poly polys[] = { make_poly(0, 1, 2, 0) };
	struct mesh m = make_mesh(verts, 3, polys, 1, NULL, 0);
	struct world *w = scene_new();
	v_arr_add(w->meshes, m);

	struct cr_scene *s = (struct cr_scene *)w;
	cr_material_set single_set = cr_scene_new_material_set(s);
	cr_material_set double_set = cr_scene_new_material_set(s);
	struct cr_shader_node *e1 = emissive_desc(1, 0, 0);
	struct cr_shader_node *e2 = emissive_desc(0, 0, 1);
	cr_material_set_add(s, single_set, e1);
	cr_material_set_add(s, double_set, e2);
	cr_material_set_sidedness(s, single_set, 0, false);
	// double_set stays double sided.

	// Two instances of the SAME mesh, separated on the Y axis.
	cr_instance a = cr_instance_new(s, 0, cr_object_mesh);
	cr_instance b = cr_instance_new(s, 0, cr_object_mesh);
	float mtx[4][4]; identity_mtx(mtx); mtx[1][3] = 3.0f;
	cr_instance_set_transform(s, a, mtx);
	identity_mtx(mtx); mtx[1][3] = -3.0f;
	cr_instance_set_transform(s, b, mtx);
	cr_instance_bind_material_set(s, a, single_set);
	cr_instance_bind_material_set(s, b, double_set);
	sync_scene(w);

	// Rays from -Z hit the geometric back faces.
	struct lightRay back_a = { .start = { 0, 3, -3 }, .direction = { 0, 0, 1 } };
	struct lightRay back_b = { .start = { 0, -3, -3 }, .direction = { 0, 0, 1 } };
	struct hitRecord ha = { .distance = FLT_MAX, .instIndex = -1 };
	struct hitRecord hb = { .distance = FLT_MAX, .instIndex = -1 };
	TASK_CHECK(!traverse_top_level_bvh(w->instances, w->topLevel, &back_a, &ha, NULL));
	TASK_CHECK(ha.instIndex < 0);
	TASK_CHECK(traverse_top_level_bvh(w->instances, w->topLevel, &back_b, &hb, NULL));
	TASK_CHECK(hb.instIndex == (int)b);
	// Front rays still hit the single-sided instance.
	struct lightRay front_a = { .start = { 0, 3, 3 }, .direction = { 0, 0, -1 } };
	struct hitRecord hf = { .distance = FLT_MAX, .instIndex = -1 };
	TASK_CHECK(traverse_top_level_bvh(w->instances, w->topLevel, &front_a, &hf, NULL));
	TASK_CHECK(hf.instIndex == (int)a);

	desc_free(e1); desc_free(e2);
	scene_destroy(w);
	return 0;
}

static int bindings_edit_swap_rebind(void) {
	struct vector verts[] = { { -1, -1, 0 }, { 1, -1, 0 }, { 0, 1, 0 } };
	struct poly polys[] = { make_poly(0, 1, 2, 0) };
	struct mesh m = make_mesh(verts, 3, polys, 1, NULL, 0);
	struct world *w = scene_new();
	v_arr_add(w->meshes, m);
	struct cr_scene *s = (struct cr_scene *)w;
	cr_material_set set_a = cr_scene_new_material_set(s);
	cr_material_set set_b = cr_scene_new_material_set(s);
	struct cr_shader_node *ea = emissive_desc(1, 0, 0);
	struct cr_shader_node *eb = emissive_desc(0, 1, 0);
	cr_material_set_add(s, set_a, ea);
	cr_material_set_add(s, set_b, eb);
	cr_material_set_sidedness(s, set_a, 0, false);
	cr_instance inst = cr_instance_new(s, 0, cr_object_mesh);
	cr_instance_bind_material_set(s, inst, set_a);
	sync_scene(w);

	struct lightRay back = { .start = { 0, 0, -3 }, .direction = { 0, 0, 1 } };
	struct hitRecord h = { .distance = FLT_MAX, .instIndex = -1 };
	TASK_CHECK(!traverse_top_level_bvh(w->instances, w->topLevel, &back, &h, NULL));

	// Edit: make set_a double sided again, then rebind the instance to set_b
	// (still single sided).  Summaries must track both operations.
	TASK_CHECK(cr_material_set_sidedness(s, set_a, 0, true));
	cr_instance_bind_material_set(s, inst, set_b);
	cr_material_set_sidedness(s, set_b, 0, false);
	sync_scene(w);
	h = (struct hitRecord){ .distance = FLT_MAX, .instIndex = -1 };
	TASK_CHECK(!traverse_top_level_bvh(w->instances, w->topLevel, &back, &h, NULL));

	// Rebind back to the now-double-sided set_a and the back face returns.
	cr_instance_bind_material_set(s, inst, set_a);
	sync_scene(w);
	h = (struct hitRecord){ .distance = FLT_MAX, .instIndex = -1 };
	TASK_CHECK(traverse_top_level_bvh(w->instances, w->topLevel, &back, &h, NULL));
	TASK_CHECK(h.instIndex == 0);

	desc_free(ea); desc_free(eb);
	scene_destroy(w);
	return 0;
}

static int bindings_update_preserves_sidedness(void) {
	struct world *w = scene_new();
	struct cr_scene *s = (struct cr_scene *)w;
	cr_material_set set = cr_scene_new_material_set(s);
	struct cr_shader_node *red = diffuse_desc(1, 0, 0);
	cr_material mat = cr_material_set_add(s, set, red);
	cr_material_set_sidedness(s, set, mat, false);
	// Replace the BSDF graph; the slot sidedness must survive.
	struct cr_shader_node *green = diffuse_desc(0, 1, 0);
	cr_material_update(s, set, mat, green);
	bool value = true;
	TASK_CHECK(cr_material_get_sidedness(s, set, mat, &value) && !value);
	desc_free(red); desc_free(green);
	scene_destroy(w);
	return 0;
}

// ---------------------------------------------------------------------------
// transport group
// ---------------------------------------------------------------------------

static int transport_degenerate_and_reversed(void) {
	struct vector verts[] = {
		{ -1, -1, 0 }, { 1, -1, 0 }, { 0, 1, 0 },
		{ -3, -1, 0 }, { -1, -1, 0 }, { -2, 1, 0 },
	};
	struct poly polys[] = {
		make_poly(0, 1, 2, 0), // +Z
		make_poly(3, 5, 4, 0), // -Z reversed winding
		make_poly(0, 0, 1, 0), // degenerate
	};
	struct mesh m = make_mesh(verts, 6, polys, 3, NULL, 0);
	struct world *w = scene_new();
	v_arr_add(w->meshes, m);
	struct cr_scene *s = (struct cr_scene *)w;
	cr_material_set set = cr_scene_new_material_set(s);
	struct cr_shader_node *e = emissive_desc(1, 1, 0);
	cr_material_set_add(s, set, e);
	cr_material_set_sidedness(s, set, 0, false);
	cr_instance inst = cr_instance_new(s, 0, cr_object_mesh);
	cr_instance_bind_material_set(s, inst, set);
	sync_scene(w);

	struct lightRay from_front = { .start = { 0, 0, 3 }, .direction = { 0, 0, -1 } };
	// The reversed-winding triangle is centered at x=-2; aim through it.
	struct lightRay from_back  = { .start = { -2, 0, -3 }, .direction = { 0, 0, 1 } };
	struct hitRecord hf = { .distance = FLT_MAX, .instIndex = -1 };
	struct hitRecord hb = { .distance = FLT_MAX, .instIndex = -1 };
	TASK_CHECK(traverse_top_level_bvh(w->instances, w->topLevel, &from_front, &hf, NULL));
	TASK_CHECK(hf.polygon == &w->meshes[0].polygons[0]);
	TASK_CHECK(traverse_top_level_bvh(w->instances, w->topLevel, &from_back, &hb, NULL));
	// From behind, only the reversed-winding triangle is front facing.
	TASK_CHECK(hb.polygon == &w->meshes[0].polygons[1]);
	if (assert_matches_reference(w, &from_front)) return 1;
	if (assert_matches_reference(w, &from_back)) return 1;
	desc_free(e);
	scene_destroy(w);
	return 0;
}

static int transport_misleading_smooth_normals(void) {
	struct vector verts[] = { { -1, -1, 0 }, { 1, -1, 0 }, { 0, 1, 0 } };
	// Smooth normals deliberately point opposite to the geometric +Z normal.
	struct vector normals[] = { { 0, 0, -1 }, { 0, 0, -1 }, { 0, 0, -1 } };
	struct poly polys[] = { make_poly(0, 1, 2, 0) };
	polys[0].hasNormals = true;
	polys[0].normalIndex[0] = polys[0].normalIndex[1] = polys[0].normalIndex[2] = 0;
	struct mesh m = make_mesh(verts, 3, polys, 1, normals, 3);
	struct world *w = scene_new();
	v_arr_add(w->meshes, m);
	struct cr_scene *s = (struct cr_scene *)w;
	cr_material_set set = cr_scene_new_material_set(s);
	struct cr_shader_node *e = emissive_desc(0, 1, 1);
	cr_material_set_add(s, set, e);
	cr_material_set_sidedness(s, set, 0, false);
	cr_instance inst = cr_instance_new(s, 0, cr_object_mesh);
	cr_instance_bind_material_set(s, inst, set);
	sync_scene(w);

	// Geometric winding says this ray sees the front face; the bogus smooth
	// normals must not influence the side decision.
	struct lightRay front = { .start = { 0, 0, 3 }, .direction = { 0, 0, -1 } };
	struct hitRecord hf = { .distance = FLT_MAX, .instIndex = -1 };
	TASK_CHECK(traverse_top_level_bvh(w->instances, w->topLevel, &front, &hf, NULL));
	TASK_CHECK(hf.polygon != NULL);
	struct lightRay back = { .start = { 0, 0, -3 }, .direction = { 0, 0, 1 } };
	struct hitRecord hb = { .distance = FLT_MAX, .instIndex = -1 };
	TASK_CHECK(!traverse_top_level_bvh(w->instances, w->topLevel, &back, &hb, NULL));
	desc_free(e);
	scene_destroy(w);
	return 0;
}

static int transport_mirrored_shear(void) {
	struct vector verts[] = { { -1, -1, 0 }, { 1, -1, 0 }, { 0, 1, 0 } };
	struct poly polys[] = { make_poly(0, 1, 2, 0) };
	struct mesh m = make_mesh(verts, 3, polys, 1, NULL, 0);
	struct world *w = scene_new();
	v_arr_add(w->meshes, m);
	struct cr_scene *s = (struct cr_scene *)w;
	cr_material_set set = cr_scene_new_material_set(s);
	struct cr_shader_node *e = emissive_desc(1, 1, 1);
	cr_material_set_add(s, set, e);
	cr_material_set_sidedness(s, set, 0, false);
	cr_instance inst = cr_instance_new(s, 0, cr_object_mesh);
	// Non-uniform scale, shear and a negative determinant (mirror on X).
	float mtx[4][4]; identity_mtx(mtx);
	mtx[0][0] = -2.0f; mtx[1][1] = 0.5f; mtx[2][2] = 1.5f;
	mtx[0][1] = 0.7f; // shear
	cr_instance_set_transform(s, inst, mtx);
	cr_instance_bind_material_set(s, inst, set);
	sync_scene(w);

	for (int k = 0; k < 16; ++k) {
		float ang = 2.0f * PI * k / 16.0f;
		struct lightRay ray = {
			.start = { 3.0f * cosf(ang), 1.5f * sinf(ang), 3.0f },
			.direction = vec_normalize((struct vector){ -ray.start.x, -ray.start.y, -3.0f })
		};
		if (assert_matches_reference(w, &ray)) return 1;
	}
	desc_free(e);
	scene_destroy(w);
	return 0;
}

static int transport_back_layer_reveal(void) {
	// Two coplanar-direction layers.  The near one is single sided and back
	// facing; the ray must pass through it and hit the farther front layer.
	struct vector near_v[] = { { -2, -2, 1 }, { 2, -2, 1 }, { 0, 2, 1 } };
	struct vector far_v[]  = { { -2, -2, -1 }, { 2, -2, -1 }, { 0, 2, -1 } };
	struct poly near_p[] = { make_poly(0, 1, 2, 0) }; // +Z normal
	// Reverse winding on the far layer: -Z normal, i.e. front facing the +Z ray.
	struct poly far_p[]  = { make_poly(0, 2, 1, 0) };
	struct mesh near_m = make_mesh(near_v, 3, near_p, 1, NULL, 0);
	struct mesh far_m  = make_mesh(far_v, 3, far_p, 1, NULL, 0);
	struct world *w = scene_new();
	v_arr_add(w->meshes, near_m);
	v_arr_add(w->meshes, far_m);
	struct cr_scene *s = (struct cr_scene *)w;
	cr_material_set set = cr_scene_new_material_set(s);
	struct cr_shader_node *e = emissive_desc(1, 1, 1);
	cr_material_set_add(s, set, e);
	cr_material_set_sidedness(s, set, 0, false);
	cr_instance near_i = cr_instance_new(s, 0, cr_object_mesh);
	cr_instance far_i  = cr_instance_new(s, 1, cr_object_mesh);
	cr_instance_bind_material_set(s, near_i, set);
	cr_instance_bind_material_set(s, far_i, set);
	sync_scene(w);

	// Ray travels +Z from behind: the near triangle (+Z normal) is back facing
	// and must be skipped; the far triangle's reversed winding faces the ray,
	// so it produces the closest surviving hit.
	struct lightRay ray = { .start = { 0, 0, -3 }, .direction = { 0, 0, 1 } };
	struct hitRecord h = { .distance = FLT_MAX, .instIndex = -1 };
	TASK_CHECK(traverse_top_level_bvh(w->instances, w->topLevel, &ray, &h, NULL));
	TASK_CHECK(h.instIndex == (int)far_i);
	TASK_CHECK(h.polygon == &w->meshes[1].polygons[0]);
	if (assert_matches_reference(w, &ray)) return 1;
	// The rejected near candidate left no trace in distance/UV/instance.
	TASK_CHECK(h.instIndex != (int)near_i);
	desc_free(e);
	scene_destroy(w);
	return 0;
}

static int transport_mixed_slots_no_cull(void) {
	// Two triangles in one mesh: slot 0 single sided, slot 1 double sided.
	struct vector verts[] = {
		{ -2, -1, 0 }, { 0, -1, 0 }, { -1, 1, 0 },
		{ 0, -1, 0 }, { 2, -1, 0 }, { 1, 1, 0 },
	};
	struct poly polys[] = { make_poly(0, 1, 2, 0), make_poly(3, 4, 5, 1) };
	struct mesh m = make_mesh(verts, 6, polys, 2, NULL, 0);
	struct world *w = scene_new();
	v_arr_add(w->meshes, m);
	struct cr_scene *s = (struct cr_scene *)w;
	cr_material_set set = cr_scene_new_material_set(s);
	struct cr_shader_node *e0 = emissive_desc(1, 0, 0);
	struct cr_shader_node *e1 = emissive_desc(0, 0, 1);
	cr_material_set_add(s, set, e0);
	cr_material_set_add(s, set, e1);
	cr_material_set_sidedness(s, set, 0, false); // slot 0 single
	// slot 1 stays double sided.
	cr_instance inst = cr_instance_new(s, 0, cr_object_mesh);
	cr_instance_bind_material_set(s, inst, set);
	sync_scene(w);

	// The root summary must refuse to cull while a double-sided face exists.
	TASK_CHECK(!w->meshes[0].summaries[set]->node_all_single[0]);
	// Aim through the interior of the double-sided triangle (x in 0..2).
	struct lightRay back = { .start = { 1, 0, -3 }, .direction = { 0, 0, 1 } };
	struct hitRecord h = { .distance = FLT_MAX, .instIndex = -1 };
	TASK_CHECK(traverse_top_level_bvh(w->instances, w->topLevel, &back, &h, NULL));
	TASK_CHECK(h.polygon == &w->meshes[0].polygons[1]); // double-sided slot hit
	if (assert_matches_reference(w, &back)) return 1;
	desc_free(e0); desc_free(e1);
	scene_destroy(w);
	return 0;
}

static int transport_path_trace_color(void) {
	struct vector verts[] = { { -1, -1, 0 }, { 1, -1, 0 }, { 0, 1, 0 } };
	struct poly polys[] = { make_poly(0, 1, 2, 0) };
	struct mesh m = make_mesh(verts, 3, polys, 1, NULL, 0);
	struct world *w = scene_new();
	v_arr_add(w->meshes, m);
	struct cr_scene *s = (struct cr_scene *)w;
	cr_material_set set = cr_scene_new_material_set(s);
	struct cr_shader_node *em = emissive_desc(1.0f, 0.25f, 0.1f);
	cr_material_set_add(s, set, em);
	cr_material_set_sidedness(s, set, 0, false);
	// Dark background so misses are easy to distinguish.
	struct cr_shader_node bg = {
		.type = cr_bsdf_background,
		.arg.background = { .color = constant_color(0.02f, 0.02f, 0.02f),
		                    .strength = constant_value(1.0) }
	};
	cr_scene_set_background(s, &bg);
	cr_instance inst = cr_instance_new(s, 0, cr_object_mesh);
	cr_instance_bind_material_set(s, inst, set);
	sync_scene(w);

	sampler *sam = sampler_new();
	sampler_init(sam, Halton, 0, 1, 0);
	struct lightRay front = { .start = { 0, 0, 3 }, .direction = { 0, 0, -1 } };
	struct lightRay back  = { .start = { 0, 0, -3 }, .direction = { 0, 0, 1 } };
	struct color cf = path_trace(front, w, 0, sam);
	struct color cb = path_trace(back, w, 0, sam);
	TASK_CHECK(cf.red > 0.9f && cf.green < 0.4f && cf.blue < 0.2f);
	TASK_CHECK(cb.red < 0.1f && cb.green < 0.1f && cb.blue < 0.1f);

	// Flip to double sided: the back ray now returns the same emissive color.
	cr_material_set_sidedness(s, set, 0, true);
	sync_scene(w);
	struct color cb2 = path_trace(back, w, 0, sam);
	TASK_CHECK(cb2.red > 0.9f && cb2.green < 0.4f && cb2.blue < 0.2f);
	sampler_destroy(sam);
	desc_free(em);
	scene_destroy(w);
	return 0;
}

static int transport_preview_image(void) {
	const char *path = getenv("SIDEDNESS_PPM");
	if (!path) path = ".task-build/sidedness.ppm";
	FILE *f = fopen(path, "rb");
	TASK_CHECK(f != NULL);
	char magic[8] = {0};
	int w = 0, h = 0, maxv = 0;
	TASK_CHECK(fscanf(f, "%7s %d %d %d", magic, &w, &h, &maxv) == 4);
	TASK_CHECK(strcmp(magic, "P3") == 0);
	TASK_CHECK(w == 48 && h == 32 && maxv == 255);

	// Independent reference for the three-panel scene emitted by the example:
	// red single-sided front panel, green single-sided back-facing panel
	// (culled to the dark background), blue double-sided back-facing panel.
	int foreground = 0, background_px = 0;
	for (int y = 0; y < h; ++y) {
		for (int x = 0; x < w; ++x) {
			int r, g, b;
			TASK_CHECK(fscanf(f, "%d %d %d", &r, &g, &b) == 3);
			int er = 5, eg = 5, eb = 5;
			// The example maps the 48 columns onto a world window of -3..3.
			float wx = -3.0f + 6.0f * (x + 0.5f) / w;
			if (wx >= -3.0f && wx < -1.0f) { er = 255; eg = 0; eb = 0; }
			else if (wx >= 1.0f) { er = 0; eg = 0; eb = 255; }
			TASK_CHECK(abs(r - er) <= 2);
			TASK_CHECK(abs(g - eg) <= 2);
			TASK_CHECK(abs(b - eb) <= 2);
			if (r + g + b > 60) foreground++;
			else background_px++;
		}
	}
	TASK_CHECK(foreground > 0 && background_px > 0);
	fclose(f);
	return 0;
}

// ---------------------------------------------------------------------------
// protocol group
// ---------------------------------------------------------------------------

static struct cr_renderer *build_roundtrip_scene(bool single) {
	struct cr_renderer *r = cr_new_renderer();
	struct cr_scene *s = cr_renderer_scene_get(r);
	cr_mesh mesh = cr_scene_mesh_new(s, "tri");
	struct cr_vertex_buf_param vbp = {0};
	struct vector verts[] = { { -1, -1, 0 }, { 1, -1, 0 }, { 0, 1, 0 } };
	vbp.vertices = (struct cr_vector *)verts;
	vbp.vertex_count = 3;
	cr_mesh_bind_vertex_buf(s, mesh, vbp);
	struct cr_face faces[] = {{
		.vertex_idx = { 0, 1, 2 },
		.normal_idx = { -1, -1, -1 },
		.texture_idx = { -1, -1, -1 },
		.mat_idx = 0,
		.has_normals = false
	}};
	cr_mesh_bind_faces(s, mesh, faces, 1);
	cr_mesh_finalize(s, mesh);
	cr_material_set set = cr_scene_new_material_set(s);
	struct cr_shader_node *e = emissive_desc(1, 0.5f, 0.25f);
	cr_material_set_add(s, set, e);
	if (single) cr_material_set_sidedness(s, set, 0, false);
	cr_instance inst = cr_instance_new(s, mesh, cr_object_mesh);
	cr_instance_bind_material_set(s, inst, set);
	desc_free(e);
	return r;
}

static int protocol_roundtrip_preserves(void) {
	struct cr_renderer *r = build_roundtrip_scene(true);
	char *data = serialize_renderer((struct renderer *)r);
	TASK_CHECK(data != NULL);
	struct renderer *out = deserialize_renderer(data);
	TASK_CHECK(out != NULL);
	struct cr_scene *s = (struct cr_scene *)out->scene;
	bool value = true;
	TASK_CHECK(cr_material_get_sidedness(s, 0, 0, &value) && !value);

	// The rebuilt scene must actually cull the back face after a sync, which
	// also proves the binding summaries were reconstructed.
	sync_scene(out->scene);
	struct lightRay back = { .start = { 0, 0, -3 }, .direction = { 0, 0, 1 } };
	struct hitRecord h = { .distance = FLT_MAX, .instIndex = -1 };
	TASK_CHECK(!traverse_top_level_bvh(out->scene->instances, out->scene->topLevel, &back, &h, NULL));
	struct lightRay front = { .start = { 0, 0, 3 }, .direction = { 0, 0, -1 } };
	h = (struct hitRecord){ .distance = FLT_MAX, .instIndex = -1 };
	TASK_CHECK(traverse_top_level_bvh(out->scene->instances, out->scene->topLevel, &front, &h, NULL));

	free(data);
	cr_destroy_renderer(r);
	cr_destroy_renderer((struct cr_renderer *)out);
	return 0;
}

static int protocol_legacy_payload_defaults_double(void) {
	struct cr_renderer *r = build_roundtrip_scene(true);
	char *data = serialize_renderer((struct renderer *)r);
	// Rewrite the payload into the legacy shape: shader_buffers is a bare
	// array of description arrays, with no sidedness field at all.
	cJSON *root = cJSON_Parse(data);
	cJSON *scene = cJSON_GetObjectItem(root, "scene");
	cJSON *buffers = cJSON_GetObjectItem(scene, "shader_buffers");
	cJSON *legacy = cJSON_CreateArray();
	cJSON *set0 = cJSON_GetArrayItem(buffers, 0);
	cJSON_AddItemToArray(legacy, cJSON_Duplicate(cJSON_GetObjectItem(set0, "descriptions"), 1));
	cJSON_DeleteItemFromObject(scene, "shader_buffers");
	cJSON_AddItemToObject(scene, "shader_buffers", legacy);
	char *old_data = cJSON_PrintUnformatted(root);
	cJSON_Delete(root);

	struct renderer *out = deserialize_renderer(old_data);
	TASK_CHECK(out != NULL);
	struct cr_scene *s = (struct cr_scene *)out->scene;
	bool value = false;
	// Missing sidedness defaults every slot to double sided.
	TASK_CHECK(cr_material_get_sidedness(s, 0, 0, &value) && value);
	sync_scene(out->scene);
	struct lightRay back = { .start = { 0, 0, -3 }, .direction = { 0, 0, 1 } };
	struct hitRecord h = { .distance = FLT_MAX, .instIndex = -1 };
	TASK_CHECK(traverse_top_level_bvh(out->scene->instances, out->scene->topLevel, &back, &h, NULL));
	TASK_CHECK(h.polygon != NULL);

	free(old_data);
	free(data);
	cr_destroy_renderer(r);
	cr_destroy_renderer((struct cr_renderer *)out);
	return 0;
}

static int protocol_roundtrip_stats(void) {
	struct cr_renderer *r = cr_new_renderer();
	struct renderer *rr = (struct renderer *)r;
	struct cr_scene *s = (struct cr_scene *)rr->scene;
	// Inject a finalized grid mesh directly; BLAS and cones are already built.
	struct mesh gm = make_grid_4096();
	cr_mesh mesh = v_arr_add(rr->scene->meshes, gm);
	cr_material_set set = cr_scene_new_material_set(s);
	struct cr_shader_node *e = emissive_desc(1, 1, 1);
	cr_material_set_add(s, set, e);
	cr_material_set_sidedness(s, set, 0, false);
	cr_instance inst = cr_instance_new(s, mesh, cr_object_mesh);
	cr_instance_bind_material_set(s, inst, set);
	desc_free(e);

	char *data = serialize_renderer(rr);
	struct renderer *out = deserialize_renderer(data);
	TASK_CHECK(out != NULL);
	sync_scene(out->scene);
	struct lightRay back = { .start = { 0, 0, -3 }, .direction = { 0, 0, 1 } };
	struct hitRecord h = { .distance = FLT_MAX, .instIndex = -1 };
	struct bvh_query_stats stats = {0};
	TASK_CHECK(!traverse_top_level_bvh_stats(out->scene->instances, out->scene->topLevel, &back, &h, NULL, &stats));
	TASK_CHECK(stats.triangle_tests == 0);
	TASK_CHECK(stats.cone_rejects >= 1);

	free(data);
	cr_destroy_renderer(r);
	cr_destroy_renderer((struct cr_renderer *)out);
	return 0;
}

// ---------------------------------------------------------------------------
// Case registry
// ---------------------------------------------------------------------------

const struct task_case task_cases[] = {
	{ "cones", "coplanar_cone_valid_with_degenerate", cones_coplanar_valid_with_degenerate },
	{ "cones", "opposite_normals_disable_cone", cones_opposite_normals_disabled },
	{ "cones", "root_reject_4096_stats", cones_root_reject_4096_stats },
	{ "cones", "tilted_grazing_vs_reference", cones_tilted_grazing },

	{ "bindings", "api_validation_and_defaults", bindings_api_validation_defaults },
	{ "bindings", "two_instances_different_sets", bindings_two_instances_different_sets },
	{ "bindings", "edit_then_swap_rebind", bindings_edit_swap_rebind },
	{ "bindings", "update_preserves_sidedness", bindings_update_preserves_sidedness },

	{ "transport", "degenerate_and_reversed_faces", transport_degenerate_and_reversed },
	{ "transport", "misleading_smooth_normals", transport_misleading_smooth_normals },
	{ "transport", "mirrored_shear_instance", transport_mirrored_shear },
	{ "transport", "back_layer_reveal", transport_back_layer_reveal },
	{ "transport", "mixed_slots_no_cull", transport_mixed_slots_no_cull },
	{ "transport", "path_trace_color", transport_path_trace_color },
	{ "transport", "preview_image_reference", transport_preview_image },

	{ "protocol", "roundtrip_preserves_sidedness", protocol_roundtrip_preserves },
	{ "protocol", "legacy_payload_double_sided", protocol_legacy_payload_defaults_double },
	{ "protocol", "roundtrip_rebuilds_cone_summary", protocol_roundtrip_stats },
};

const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
