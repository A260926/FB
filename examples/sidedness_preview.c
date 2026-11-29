//
//  sidedness_preview.c
//
//  Windowless preview for per-slot triangle sidedness.  Renders a 48x32
//  binary PPM (P3) to the path given on the command line.  An orthographic
//  camera looks along +Z at three rectangular regions:
//
//    left   (x in [-3,-1)): red,   single sided, geometric front faces the
//                                      camera  -> visible
//    middle (x in [-1, 1)): green, single sided, front faces away from the
//                                      camera  -> culled, background shows
//    right  (x in [ 1, 3)): blue,  double sided, seen from behind -> visible
//
//  The image is written straight from path_trace() output so the colors are
//  the actual material responses, not a hand-picked buffer.
//

#include <stdio.h>
#include <stdlib.h>
#include <math.h>

#include <v.h>
#include <c-ray/c-ray.h>
#include <datatypes/scene.h>
#include <datatypes/mesh.h>
#include <renderer/renderer.h>
#include <renderer/pathtrace.h>
#include <renderer/samplers/sampler.h>
#include <common/vector.h>
#include <common/color.h>
#include <common/node_parse.h>

#define IMG_W 48
#define IMG_H 32

static struct cr_color_node *color_node(float r, float g, float b) {
	struct cr_color_node *n = calloc(1, sizeof(*n));
	n->type = cr_cn_constant;
	n->arg.constant = (struct cr_color){ r, g, b, 1.0f };
	return n;
}

static struct cr_value_node *value_node(double v) {
	struct cr_value_node *n = calloc(1, sizeof(*n));
	n->type = cr_vn_constant;
	n->arg.constant = v;
	return n;
}

static struct cr_shader_node *emissive(float r, float g, float b) {
	struct cr_shader_node *n = calloc(1, sizeof(*n));
	n->type = cr_bsdf_emissive;
	n->arg.emissive.color = color_node(r, g, b);
	n->arg.emissive.strength = value_node(1.0);
	return n;
}

// Adds a rectangular mesh spanning x0..x1, y -2..2 at the given z.  When
// `faces_camera` is true the winding is chosen so that the geometric front
// normal points towards -Z (the camera side).
static cr_mesh add_quad(struct cr_scene *s, const char *name,
                        float x0, float x1, float z, bool faces_camera,
                        unsigned material_slot) {
	cr_mesh mesh = cr_scene_mesh_new(s, name);
	struct vector verts[4] = {
		{ x0, -2.0f, z }, { x1, -2.0f, z }, { x1, 2.0f, z }, { x0, 2.0f, z }
	};
	cr_mesh_bind_vertex_buf(s, mesh, (struct cr_vertex_buf_param){
		.vertices = (struct cr_vector *)verts, .vertex_count = 4 });
	struct cr_face faces[2];
	memset(faces, 0, sizeof(faces));
	for (int i = 0; i < 2; ++i) {
		faces[i].normal_idx[0] = faces[i].normal_idx[1] = faces[i].normal_idx[2] = -1;
		faces[i].texture_idx[0] = faces[i].texture_idx[1] = faces[i].texture_idx[2] = -1;
		faces[i].mat_idx = material_slot;
	}
	if (faces_camera) {
		// Winding whose cross product points towards -Z.
		faces[0].vertex_idx[0] = 0; faces[0].vertex_idx[1] = 3; faces[0].vertex_idx[2] = 2;
		faces[1].vertex_idx[0] = 0; faces[1].vertex_idx[1] = 2; faces[1].vertex_idx[2] = 1;
	} else {
		// Default +Z front normal.
		faces[0].vertex_idx[0] = 0; faces[0].vertex_idx[1] = 1; faces[0].vertex_idx[2] = 2;
		faces[1].vertex_idx[0] = 0; faces[1].vertex_idx[1] = 2; faces[1].vertex_idx[2] = 3;
	}
	cr_mesh_bind_faces(s, mesh, faces, 2);
	cr_mesh_finalize(s, mesh);
	return mesh;
}

static int clamp_byte(float v) {
	int b = (int)(v * 255.0f + 0.5f);
	return b < 0 ? 0 : (b > 255 ? 255 : b);
}

int main(int argc, char **argv) {
	if (argc != 2) {
		fprintf(stderr, "usage: %s output.ppm\n", argv[0]);
		return 2;
	}

	struct cr_renderer *renderer = cr_new_renderer();
	struct cr_scene *s = cr_renderer_scene_get(renderer);
	struct world *w = (struct world *)s;

	// Dark background so a culled panel is unmistakable.
	struct cr_shader_node bg = {
		.type = cr_bsdf_background,
		.arg.background = { .color = color_node(0.02f, 0.02f, 0.02f),
		                    .strength = value_node(1.0) }
	};
	cr_scene_set_background(s, &bg);

	// One material set: slot 0 green (single), slot 1 blue (double).
	cr_material_set set = cr_scene_new_material_set(s);
	struct cr_shader_node *green = emissive(0.0f, 1.0f, 0.0f);
	struct cr_shader_node *blue  = emissive(0.0f, 0.0f, 1.0f);
	cr_material_set_add(s, set, green);
	cr_material_set_add(s, set, blue);
	cr_material_set_sidedness(s, set, 0, false); // green: single sided
	// blue stays double sided, the default.

	// Back layer at z=0, front normals on +Z, away from the camera.
	cr_mesh middle = add_quad(s, "middle-single", -1.0f, 1.0f, 0.0f, false, 0);
	cr_mesh right  = add_quad(s, "right-double",  1.0f, 3.0f, 0.0f, false, 1);
	// Front layer at z=-2 with its front normal facing the camera; red uses a
	// dedicated single-sided set.
	cr_material_set red_set = cr_scene_new_material_set(s);
	struct cr_shader_node *red = emissive(1.0f, 0.0f, 0.0f);
	cr_material_set_add(s, red_set, red);
	cr_material_set_sidedness(s, red_set, 0, false);
	cr_mesh left = add_quad(s, "left-front", -3.0f, -1.0f, -2.0f, true, 0);

	cr_instance i_middle = cr_instance_new(s, middle, cr_object_mesh);
	cr_instance i_right  = cr_instance_new(s, right,  cr_object_mesh);
	cr_instance i_left   = cr_instance_new(s, left,   cr_object_mesh);
	cr_instance_bind_material_set(s, i_middle, set);
	cr_instance_bind_material_set(s, i_right, set);
	cr_instance_bind_material_set(s, i_left, red_set);

	// Finish the asynchronous BLAS builds and rebuild the cone summaries.
	v_threadpool_wait(w->bg_worker);
	update_toplevel_bvh(w);

	FILE *out = fopen(argv[1], "wb");
	if (!out) {
		perror(argv[1]);
		return 3;
	}
	fprintf(out, "P3\n%d %d\n255\n", IMG_W, IMG_H);

	sampler *sam = sampler_new();
	for (int y = 0; y < IMG_H; ++y) {
		for (int x = 0; x < IMG_W; ++x) {
			float wx = -3.0f + 6.0f * (x + 0.5f) / IMG_W;
			float wy = -2.0f + 4.0f * (y + 0.5f) / IMG_H;
			sampler_init(sam, Halton, 0, 1, (uint32_t)(y * IMG_W + x));
			struct lightRay ray = {
				.start = { wx, wy, -5.0f },
				.direction = { 0.0f, 0.0f, 1.0f },
				.type = rt_camera
			};
			struct color c = path_trace(ray, w, 0, sam);
			fprintf(out, "%d %d %d\n", clamp_byte(c.red), clamp_byte(c.green), clamp_byte(c.blue));
		}
	}
	sampler_destroy(sam);
	fclose(out);

	cr_shader_node_free(green);
	cr_shader_node_free(blue);
	cr_shader_node_free(red);
	cr_destroy_renderer(renderer);
	return 0;
}
