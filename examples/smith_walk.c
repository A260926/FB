/****************************************************************************
 *      examples/smith_walk.c
 *
 *      C API example for the smith_conductor continuous Smith/GGX random walk.
 *      Renders metal spheres with different roughness through the production
 *      PathIntegrator smith_walk mode and writes a binary PPM plus linear CSV.
 *
 *      This library is free software; you can redistribute it and/or
 *      modify it under the terms of the GNU Lesser General Public
 *      License as published by the Free Software Foundation; either
 *      version 2.1 of the License, or (at your option) any later version.
 */

#include "yafaray_c_api.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define RES 64

struct error_state
{
	int count;
	char last[512];
};

static void error_callback(yafaray_LogLevel level, size_t datetime, const char *time_of_day, const char *description, void *data)
{
	(void)datetime;
	(void)time_of_day;
	struct error_state *state = (struct error_state *)data;
	if(level == YAFARAY_LOG_LEVEL_ERROR)
	{
		++state->count;
		if(description)
		{
			snprintf(state->last, sizeof(state->last), "%s", description);
		}
	}
}

static float pixels[RES * RES * 3];

static void put_pixel(const char *layer, int x, int y, float r, float g, float b, float a, void *data)
{
	(void)a;
	(void)data;
	if(strcmp(layer, "Combined") && strcmp(layer, "combined")) return;
	if(x < 0 || y < 0 || x >= RES || y >= RES) return;
	const int i = 3 * (y * RES + x);
	pixels[i] = r;
	pixels[i + 1] = g;
	pixels[i + 2] = b;
}

static void fail(const char *message, struct error_state *state)
{
	fprintf(stderr, "smith_walk example failed: %s", message);
	if(state->count > 0) fprintf(stderr, " (logger error: %s)", state->last);
	fputc('\n', stderr);
}

static size_t make_smith(yafaray_Scene *scene, yafaray_ParamMap *p, yafaray_ParamMapList *nodes,
		const char *name, float alpha, float eta, float k, int budget, int *ok)
{
	yafaray_clearParamMap(p);
	yafaray_setParamMapString(p, "type", "smith_conductor");
	yafaray_setParamMapFloat(p, "alpha_x", alpha);
	yafaray_setParamMapFloat(p, "alpha_y", alpha);
	yafaray_setParamMapColor(p, "eta", eta, eta, eta, 1.0);
	yafaray_setParamMapColor(p, "k", k, k, k, 1.0);
	yafaray_setParamMapBool(p, "unit_fresnel", YAFARAY_BOOL_FALSE);
	yafaray_setParamMapInt(p, "max_internal_events", budget);
	size_t id = 0;
	const yafaray_ResultFlags flags = yafaray_createMaterial(scene, &id, name, p, nodes);
	if(flags & (YAFARAY_RESULT_ERROR_TYPE_UNKNOWN_PARAM | YAFARAY_RESULT_ERROR_WRONG_PARAM_TYPE | YAFARAY_RESULT_ERROR_WHILE_CREATING)) *ok = 0;
	return id;
}

static size_t make_simple(yafaray_Scene *scene, yafaray_ParamMap *p, yafaray_ParamMapList *nodes,
		const char *type, const char *name, float r, float g, float b, int *ok)
{
	yafaray_clearParamMap(p);
	yafaray_setParamMapString(p, "type", type);
	yafaray_setParamMapColor(p, "color", r, g, b, 1.0);
	if(!strcmp(type, "light_mat"))
	{
		yafaray_setParamMapFloat(p, "power", 1.0);
		yafaray_setParamMapBool(p, "double_sided", YAFARAY_BOOL_TRUE);
	}
	size_t id = 0;
	const yafaray_ResultFlags flags = yafaray_createMaterial(scene, &id, name, p, nodes);
	if(flags & YAFARAY_RESULT_ERROR_WHILE_CREATING) *ok = 0;
	return id;
}

/* Add a UV sphere as a production mesh object (the built-in "sphere" primitive requires
 * a material-name parameter and is unsuitable for material-id assignment through this API
 * path, so spheres are generated as closed quad meshes with a well defined tangent basis). */
static void add_sphere(yafaray_Scene *scene, yafaray_ParamMap *p, const char *name,
		double cx, double cy, double cz, double radius, size_t material, int *ok)
{
	yafaray_clearParamMap(p);
	yafaray_setParamMapString(p, "type", "mesh");
	size_t object = 0;
	if(yafaray_createObject(scene, &object, name, p) & YAFARAY_RESULT_ERROR_WHILE_CREATING) *ok = 0;
	const int segments = 28;
	const int rings = 14;
	for(int j = 0; j <= rings; ++j)
	{
		const double theta = M_PI * (double)j / (double)rings;
		const double sy = sin(theta);
		const double cz_local = cos(theta);
		for(int i = 0; i < segments; ++i)
		{
			const double phi = 2.0 * M_PI * (double)i / (double)segments;
			const double x = radius * sy * cos(phi);
			const double y = radius * cz_local;
			const double z = radius * sy * sin(phi);
			yafaray_addVertex(scene, object, cx + x, cy + y, cz + z);
		}
	}
	for(int j = 0; j < rings; ++j)
	{
		for(int i = 0; i < segments; ++i)
		{
			const size_t a = (size_t)j * segments + (size_t)i;
			const size_t b = (size_t)j * segments + (size_t)((i + 1) % segments);
			const size_t c = (size_t)(j + 1) * segments + (size_t)i;
			const size_t d = (size_t)(j + 1) * segments + (size_t)((i + 1) % segments);
			if(!yafaray_addQuad(scene, object, a, b, d, c, material)) *ok = 0;
		}
	}
	if(!yafaray_initObject(scene, object, material)) *ok = 0;
}

static void add_tri(yafaray_Scene *scene, yafaray_ParamMap *p, const char *name,
		double ax, double ay, double az, double bx, double by, double bz,
		double cx, double cy, double cz, size_t material, int *ok)
{
	yafaray_clearParamMap(p);
	yafaray_setParamMapString(p, "type", "mesh");
	size_t object = 0;
	if(yafaray_createObject(scene, &object, name, p) & YAFARAY_RESULT_ERROR_WHILE_CREATING) *ok = 0;
	yafaray_addVertex(scene, object, ax, ay, az);
	yafaray_addVertex(scene, object, bx, by, bz);
	yafaray_addVertex(scene, object, cx, cy, cz);
	if(!yafaray_addTriangle(scene, object, 0, 1, 2, material)) *ok = 0;
	if(!yafaray_initObject(scene, object, material)) *ok = 0;
}

int main(int argc, char **argv)
{
	if(argc < 2)
	{
		fprintf(stderr, "usage: %s <output directory>\n", argv[0]);
		return 2;
	}
	char ppm_path[1024];
	char csv_path[1024];
	snprintf(ppm_path, sizeof(ppm_path), "%s/smith.ppm", argv[1]);
	snprintf(csv_path, sizeof(csv_path), "%s/smith.csv", argv[1]);
	/* Never leave stale success products from a previous run. */
	remove(ppm_path);
	remove(csv_path);

	struct error_state errors = {0, {0}};
	int ok = 1;
	yafaray_Logger *logger = yafaray_createLogger("smith_walk_example", error_callback, &errors, YAFARAY_DISPLAY_CONSOLE_HIDDEN);
	yafaray_Scene *scene = yafaray_createScene(logger, "smith spheres");
	yafaray_ParamMap *p = yafaray_createParamMap();
	yafaray_ParamMapList *nodes = yafaray_createParamMapList();

	/* Three roughness levels of the same complex-IOR conductor (copper-like RGB eta/k). */
	const size_t mat_smooth = make_smith(scene, p, nodes, "copper_smooth", 0.05, 0.35, 3.0, 4096, &ok);
	const size_t mat_mid = make_smith(scene, p, nodes, "copper_mid", 0.25, 0.35, 3.0, 4096, &ok);
	const size_t mat_rough = make_smith(scene, p, nodes, "copper_rough", 0.8, 0.35, 3.0, 4096, &ok);
	const size_t mat_floor = make_simple(scene, p, nodes, "shinydiffusemat", "floor", 0.25, 0.25, 0.28, &ok);
	const size_t mat_emitter = make_simple(scene, p, nodes, "light_mat", "ceiling_light", 0.9, 0.85, 0.75, &ok);

	/* Invalid parameters must be rejected, never producing a half-built material. */
	yafaray_clearParamMap(p);
	yafaray_setParamMapString(p, "type", "smith_conductor");
	yafaray_setParamMapFloat(p, "alpha_x", 0.001); /* below the 0.02 lower bound */
	yafaray_setParamMapFloat(p, "alpha_y", 0.5);
	size_t bad_id = 0;
	const yafaray_ResultFlags bad_flags = yafaray_createMaterial(scene, &bad_id, "must_be_rejected", p, nodes);
	if(!(bad_flags & YAFARAY_RESULT_ERROR_WHILE_CREATING))
	{
		fail("invalid smith_conductor parameters were accepted", &errors);
		ok = 0;
	}
	/* The rejection above is an expected, deliberately triggered error; any further
	 * logger error is a genuine failure of the render. */
	const int expected_error_count = errors.count;

	add_sphere(scene, p, "sphere_smooth", -1.6, 0.7, 0.0, 0.7, mat_smooth, &ok);
	add_sphere(scene, p, "sphere_mid", 0.0, 0.7, 0.0, 0.7, mat_mid, &ok);
	add_sphere(scene, p, "sphere_rough", 1.6, 0.7, 0.0, 0.7, mat_rough, &ok);
	/* Large diffuse floor and a finite emissive panel. */
	add_tri(scene, p, "floor", -8.0, 0.0, -6.0, 8.0, 0.0, -6.0, 8.0, 0.0, 6.0, mat_floor, &ok);
	add_tri(scene, p, "floor_2", -8.0, 0.0, -6.0, 8.0, 0.0, 6.0, -8.0, 0.0, 6.0, mat_floor, &ok);
	add_tri(scene, p, "emitter", -2.0, 3.2, -2.0, 2.0, 3.2, -2.0, 2.0, 3.2, 2.0, mat_emitter, &ok);
	add_tri(scene, p, "emitter_2", -2.0, 3.2, -2.0, 2.0, 3.2, 2.0, -2.0, 3.2, 2.0, mat_emitter, &ok);

	yafaray_clearParamMap(p);
	yafaray_setParamMapString(p, "type", "constant");
	yafaray_setParamMapColor(p, "color", 0.04, 0.05, 0.08, 1.0);
	if(yafaray_defineBackground(scene, p) & YAFARAY_RESULT_ERROR_WHILE_CREATING) ok = 0;

	yafaray_clearParamMap(p);
	yafaray_setParamMapString(p, "type", "pathtracing");
	yafaray_setParamMapInt(p, "threads", 1);
	yafaray_setParamMapInt(p, "path_samples", 16);
	yafaray_setParamMapInt(p, "bounces", 4);
	yafaray_setParamMapBool(p, "smith_walk", YAFARAY_BOOL_TRUE);
	yafaray_SurfaceIntegrator *it = yafaray_createSurfaceIntegrator(logger, "smith path", p);
	if(!it) ok = 0;

	yafaray_clearParamMap(p);
	yafaray_setParamMapInt(p, "width", RES);
	yafaray_setParamMapInt(p, "height", RES);
	yafaray_setParamMapInt(p, "AA_passes", 1);
	yafaray_setParamMapInt(p, "AA_minsamples", 1);
	yafaray_setParamMapString(p, "filter_type", "box");
	yafaray_Film *film = yafaray_createFilm(logger, it, "smith film", p);
	if(!film) ok = 0;
	yafaray_setPutPixelCallback(film, put_pixel, NULL);

	yafaray_clearParamMap(p);
	yafaray_setParamMapString(p, "type", "perspective");
	yafaray_setParamMapInt(p, "resx", RES);
	yafaray_setParamMapInt(p, "resy", RES);
	yafaray_setParamMapFloat(p, "focal", 1.0);
	yafaray_setParamMapVector(p, "from", 0.0, 1.4, 5.0);
	yafaray_setParamMapVector(p, "to", 0.0, 0.7, 0.0);
	yafaray_setParamMapVector(p, "up", 0.0, 1.0, 0.0);
	if(yafaray_defineCamera(film, p) & YAFARAY_RESULT_ERROR_WHILE_CREATING) ok = 0;

	yafaray_RenderControl *rc = yafaray_createRenderControl();
	yafaray_RenderMonitor *rm = yafaray_createRenderMonitor(NULL, NULL, YAFARAY_DISPLAY_CONSOLE_HIDDEN);
	yafaray_setRenderControlForNormalStart(rc);
	if(!yafaray_preprocessScene(scene, rc, yafaray_checkAndClearSceneModifiedFlags(scene))) ok = 0;
	yafaray_preprocessSurfaceIntegrator(rm, it, rc, scene);
	yafaray_render(rc, rm, it, film);
	if(errors.count != expected_error_count)
	{
		fail("logger reported an unexpected render error", &errors);
		ok = 0;
	}

	yafaray_destroyRenderMonitor(rm);
	yafaray_destroyRenderControl(rc);
	yafaray_destroyFilm(film);
	yafaray_destroySurfaceIntegrator(it);
	yafaray_destroyParamMapList(nodes);
	yafaray_destroyParamMap(p);
	yafaray_destroyScene(scene);
	yafaray_destroyLogger(logger);

	if(!ok) return 1;

	/* Binary PPM output (clamped display values). */
	FILE *ppm = fopen(ppm_path, "wb");
	if(!ppm)
	{
		fail("cannot open smith.ppm for writing", &errors);
		return 1;
	}
	fprintf(ppm, "P6\n%d %d\n255\n", RES, RES);
	for(int i = 0; i < RES * RES * 3; ++i)
	{
		const float v = fminf(1.f, fmaxf(0.f, pixels[i]));
		const unsigned char byte = (unsigned char)(255.f * v + 0.5f);
		fwrite(&byte, 1, 1, ppm);
	}
	if(fclose(ppm))
	{
		fail("failed while writing smith.ppm", &errors);
		return 1;
	}

	/* Linear per-pixel CSV output, unclamped linear radiance values. */
	FILE *csv = fopen(csv_path, "w");
	if(!csv)
	{
		fail("cannot open smith.csv for writing", &errors);
		return 1;
	}
	fprintf(csv, "x,y,r,g,b\n");
	for(int y = 0; y < RES; ++y)
	{
		for(int x = 0; x < RES; ++x)
		{
			const int i = 3 * (y * RES + x);
			fprintf(csv, "%d,%d,%.9g,%.9g,%.9g\n", x, y, pixels[i], pixels[i + 1], pixels[i + 2]);
		}
	}
	if(fclose(csv))
	{
		fail("failed while writing smith.csv", &errors);
		return 1;
	}

	printf("smith_walk example wrote %s and %s (logger errors: %d)\n", ppm_path, csv_path, errors.count);
	return 0;
}
