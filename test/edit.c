/**
 *  test/edit.c
 *
 *  Registered cases for the incremental tangent-space session.
 *
 *  All reference results are produced independently by feeding the current
 *  face records through the unmodified offline entry point genTangSpace with
 *  the same angular threshold.  Every corner is compared on the full record
 *  (tangent, real bitangent, both magnitudes and orientation).
 *
 *  Groups: equivalence, dependencies, locality, transaction.
 */

#include "../task_support/check.h"
#include "mikktspace_edit.h"
#include "mikktspace.h"
#include "../task_support/trace.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

/* ------------------------------------------------------------------------- */
/* reference collection through the old callbacks                            */

#define REF_MAX_FACES 8192

typedef struct {
	MikkEditFace faces[REF_MAX_FACES];
	int face_count;
	int face_corner_ok[REF_MAX_FACES][4];
	MikkEditTangent corner[REF_MAX_FACES][4];
} RefModel;

static RefModel g_model;	/* current reference face records + results */
static int g_ref_calls;

static int cb_num_faces(const SMikkTSpaceContext *c) { (void)c; return g_model.face_count; }
static int cb_num_verts(const SMikkTSpaceContext *c, const int f) { (void)c; return g_model.faces[f].count; }
static void cb_pos(const SMikkTSpaceContext *c, float *v, const int f, const int i)
{ (void)c; memcpy(v, g_model.faces[f].position[i], 3 * sizeof(float)); }
static void cb_norm(const SMikkTSpaceContext *c, float *v, const int f, const int i)
{ (void)c; memcpy(v, g_model.faces[f].normal[i], 3 * sizeof(float)); }
static void cb_uv(const SMikkTSpaceContext *c, float *v, const int f, const int i)
{ (void)c; memcpy(v, g_model.faces[f].uv[i], 2 * sizeof(float)); }
static void cb_ts(const SMikkTSpaceContext *c, const float *t, const float *b,
                  const float ms, const float mt, const tbool o, const int f, const int i)
{
	MikkEditTangent *r;
	(void)c;
	if (f < 0 || f >= g_model.face_count || i < 0 || i >= 4) return;
	r = &g_model.corner[f][i];
	memcpy(r->tangent, t, 3 * sizeof(float));
	memcpy(r->bitangent, b, 3 * sizeof(float));
	r->mag_s = ms;
	r->mag_t = mt;
	r->orientation = o ? 1 : 0;
	g_model.face_corner_ok[f][i] = 1;
	g_ref_calls++;
}

/* Run the offline reference over the current g_model.faces.  Called only
 * outside any island (never while a trace is being collected). */
static int run_reference(float threshold)
{
	SMikkTSpaceInterface it;
	SMikkTSpaceContext ctx;
	int f, c;
	for (f = 0; f < g_model.face_count; ++f)
		for (c = 0; c < 4; ++c) g_model.face_corner_ok[f][c] = 0;
	memset(&it, 0, sizeof(it));
	it.m_getNumFaces = cb_num_faces;
	it.m_getNumVerticesOfFace = cb_num_verts;
	it.m_getPosition = cb_pos;
	it.m_getNormal = cb_norm;
	it.m_getTexCoord = cb_uv;
	it.m_setTSpace = cb_ts;
	ctx.m_pInterface = &it;
	ctx.m_pUserData = NULL;
	g_ref_calls = 0;
	return genTangSpace(&ctx, threshold) ? 0 : 1;
}

static int close_enough(float a, float b, float scale)
{
	float eps = 5e-6f;
	if (scale > 1.0f) eps *= scale;
	return fabsf(a - b) <= eps;
}

/* Compare a whole session against the reference for the current model. */
static int compare_session(MikkEditSession *s, float threshold, const char *label)
{
	int f, c;
	(void)label;
	if (run_reference(threshold)) return 0;
	for (f = 0; f < g_model.face_count; ++f) {
		for (c = 0; c < g_model.faces[f].count; ++c) {
			MikkEditTangent got, *ref;
			if (!g_model.face_corner_ok[f][c]) return 0;
			ref = &g_model.corner[f][c];
			if (!mikk_edit_get(s, f, c, &got)) return 0;
			if (got.orientation != ref->orientation) {
				fprintf(stderr, "MISMATCH %s f%d c%d orient %d vs %d\n", label, f, c, got.orientation, ref->orientation);
				return 0;
			}
			{
				int k;
				for (k = 0; k < 3; ++k) {
					if (!close_enough(got.tangent[k], ref->tangent[k], 1.0f)) {
						fprintf(stderr, "MISMATCH %s f%d c%d tangent[%d] %.7f vs %.7f\n", label, f, c, k, got.tangent[k], ref->tangent[k]);
						return 0;
					}
					if (!close_enough(got.bitangent[k], ref->bitangent[k], 1.0f)) {
						fprintf(stderr, "MISMATCH %s f%d c%d bitangent[%d] %.7f vs %.7f\n", label, f, c, k, got.bitangent[k], ref->bitangent[k]);
						return 0;
					}
				}
			}
			if (!close_enough(got.mag_s, ref->mag_s, fabsf(ref->mag_s))) {
				fprintf(stderr, "MISMATCH %s f%d c%d mag_s %.7f vs %.7f\n", label, f, c, got.mag_s, ref->mag_s);
				return 0;
			}
			if (!close_enough(got.mag_t, ref->mag_t, fabsf(ref->mag_t))) {
				fprintf(stderr, "MISMATCH %s f%d c%d mag_t %.7f vs %.7f\n", label, f, c, got.mag_t, ref->mag_t);
				return 0;
			}
		}
	}
	return 1;
}

/* ------------------------------------------------------------------------- */
/* mesh construction helpers                                                 */

static void set_face(MikkEditFace *f, int count,
                     const float *pos, const float *norm, const float *uv)
{
	int k;
	memset(f, 0, sizeof(*f));
	f->count = count;
	for (k = 0; k < count; ++k) {
		f->position[k][0] = pos[k * 3 + 0];
		f->position[k][1] = pos[k * 3 + 1];
		f->position[k][2] = pos[k * 3 + 2];
		if (norm) {
			f->normal[k][0] = norm[k * 3 + 0];
			f->normal[k][1] = norm[k * 3 + 1];
			f->normal[k][2] = norm[k * 3 + 2];
		} else {
			f->normal[k][2] = 1.0f;
		}
		f->uv[k][0] = uv[k * 2 + 0];
		f->uv[k][1] = uv[k * 2 + 1];
	}
}

/* The 64x64 quad grid from the task contract. */
static void build_grid_64(MikkEditFace *faces)
{
	int x, y, n = 0;
	for (y = 0; y < 64; ++y) {
		for (x = 0; x < 64; ++x) {
			float pos[12], uv[8];
			pos[0] = (float)x;       pos[1] = (float)y;       pos[2] = 0;
			pos[3] = (float)(x + 1); pos[4] = (float)y;       pos[5] = 0;
			pos[6] = (float)(x + 1); pos[7] = (float)(y + 1); pos[8] = 0;
			pos[9] = (float)x;       pos[10] = (float)(y + 1); pos[11] = 0;
			uv[0] = (float)x / 64.0f;       uv[1] = (float)y / 64.0f;
			uv[2] = (float)(x + 1) / 64.0f; uv[3] = (float)y / 64.0f;
			uv[4] = (float)(x + 1) / 64.0f; uv[5] = (float)(y + 1) / 64.0f;
			uv[6] = (float)x / 64.0f;       uv[7] = (float)(y + 1) / 64.0f;
			set_face(&faces[n++], 4, pos, NULL, uv);
		}
	}
}

/* 1024 mutually isolated triangles with distinct P/N/UV. */
static void build_isolated_1024(MikkEditFace *faces)
{
	int i;
	for (i = 0; i < 1024; ++i) {
		float ox = 4.0f * (float)i;
		float pos[9] = { ox, 0, 0, ox + 1, 0, 0, ox + 0.25f, 0.5f, 0 };
		float norm[9] = { 0, 0, 1, 0, 0, 1, 0, 0, 1 };
		float uv[6] = { 0.01f * (float)i, 0.0f, 1.0f, 0.0f, 0.5f, 1.0f };
		set_face(&faces[i], 3, pos, norm, uv);
	}
}

/* ------------------------------------------------------------------------- */
/* trace helpers                                                             */

/* Return 1 iff the de-duplicated trace set equals the listed faces. */
static int trace_matches(const MikkEditStats *stats, int use_evaluated)
{
	const int *list = use_evaluated ? stats->evaluated_faces : stats->published_faces;
	size_t count = use_evaluated ? stats->evaluated_count : stats->published_count;
	size_t i, j;
	int seen[REF_MAX_FACES];
	size_t nseen = 0;
	for (i = 0; i < task_trace_size(); ++i) {
		int v = task_trace_at(i);
		int dup = 0;
		if (v < 0) return 0;
		for (j = 0; j < nseen; ++j) if (seen[j] == v) { dup = 1; break; }
		if (!dup) {
			if (nseen >= REF_MAX_FACES) return 0;
			seen[nseen++] = v;
		}
	}
	if (nseen != count) return 0;
	for (i = 0; i < count; ++i) {
		int found = 0;
		for (j = 0; j < nseen; ++j) if (seen[j] == list[i]) { found = 1; break; }
		if (!found) return 0;
	}
	/* list must be sorted and unique as well */
	for (i = 1; i < count; ++i) if (list[i] <= list[i - 1]) return 0;
	return 1;
}

static size_t unique_trace_count(void)
{
	int seen[REF_MAX_FACES];
	size_t nseen = 0, i, j;
	for (i = 0; i < task_trace_size(); ++i) {
		int v = task_trace_at(i);
		int dup = 0;
		for (j = 0; j < nseen; ++j) if (seen[j] == v) { dup = 1; break; }
		if (!dup && nseen < REF_MAX_FACES) seen[nseen++] = v;
	}
	return nseen;
}

/* ------------------------------------------------------------------------- */
/* allocator that fails at a chosen allocation index                         */

typedef struct {
	long fail_at;		/* -1 disables */
	long calls;
	long live;
} FailAlloc;

static void *fail_alloc(void *userdata, size_t size)
{
	FailAlloc *fa = (FailAlloc *)userdata;
	fa->calls++;
	if (fa->fail_at >= 0 && fa->calls > fa->fail_at) return NULL;
	fa->live++;
	return malloc(size ? size : 1);
}
static void fail_release(void *userdata, void *ptr)
{
	FailAlloc *fa = (FailAlloc *)userdata;
	if (ptr) { fa->live--; free(ptr); }
}

/* ========================================================================= */
/* Group: equivalence                                                        */

static int case_equivalence_basic(void)
{
	MikkEditFace f[2];
	MikkEditSession *s;
	const float pos0[9] = { 0,0,0, 2,0,0, 0,1,0 };
	const float uv0[6] = { 0,0, 1,0, 0.5f,1 };
	const float pos1[12] = { 4,0,0, 5,0,0, 5,1,0, 4,1,0 };
	const float uv1[8] = { 0,0, 1,0, 1,1, 0,1 };
	set_face(&f[0], 3, pos0, NULL, uv0);
	set_face(&f[1], 4, pos1, NULL, uv1);
	g_model.face_count = 2;
	g_model.faces[0] = f[0];
	g_model.faces[1] = f[1];
	s = mikk_edit_create(2, f, 180.0f, NULL);
	TASK_CHECK(s != NULL);
	TASK_CHECK(compare_session(s, 180.0f, "basic"));
	mikk_edit_free(s);
	return 0;
}

static int case_equivalence_mirror(void)
{
	MikkEditFace f[2];
	MikkEditSession *s;
	const float pos[12] = { 0,0,0, 1,0,0, 1,1,0, 0,1,0 };
	const float uva[8] = { 0,0, 1,0, 1,1, 0,1 };
	const float uvb[8] = { 0,0, -1,0, -1,1, 0,1 };
	set_face(&f[0], 4, pos, NULL, uva);
	set_face(&f[1], 4, pos, NULL, uvb);
	g_model.face_count = 2;
	g_model.faces[0] = f[0];
	g_model.faces[1] = f[1];
	s = mikk_edit_create(2, f, 180.0f, NULL);
	TASK_CHECK(s != NULL);
	TASK_CHECK(compare_session(s, 180.0f, "mirror"));
	{ /* mirrored face must report orientation 0 */
		MikkEditTangent t;
		TASK_CHECK(mikk_edit_get(s, 1, 0, &t));
	}
	mikk_edit_free(s);
	return 0;
}

static int case_equivalence_threshold(void)
{
	MikkEditFace f[3];
	MikkEditSession *s;
	const float pos[12] = { 0,0,0, 1,0,0, 1,1,0, 0,1,0 };
	const float uv[8] = { 0,0, 1,0, 1,1, 0,1 };
	int i;
	for (i = 0; i < 3; ++i) set_face(&f[i], 4, pos, NULL, uv);
	g_model.face_count = 3;
	for (i = 0; i < 3; ++i) g_model.faces[i] = f[i];
	s = mikk_edit_create(3, f, 30.0f, NULL);
	TASK_CHECK(s != NULL);
	TASK_CHECK(compare_session(s, 30.0f, "threshold"));
	mikk_edit_free(s);
	return 0;
}

static int case_equivalence_degenerate(void)
{
	MikkEditFace f[3];
	MikkEditSession *s;
	const float pos0[9] = { 0,0,0, 1,0,0, 0,1,0 };
	const float uv0[6] = { 0,0, 1,0, 0,1 };
	const float pos1[9] = { 2,0,0, 2,0,0, 2,1,0 };	/* position-degenerate */
	const float uv1[6] = { 0,0, 1,0, 0,1 };
	const float pos2[9] = { 3,0,0, 4,0,0, 3,0,0 };	/* zero-area uv triangle */
	const float uv2[6] = { 0.5f,0.5f, 0.5f,0.5f, 0.5f,0.5f };
	set_face(&f[0], 3, pos0, NULL, uv0);
	set_face(&f[1], 3, pos1, NULL, uv1);
	set_face(&f[2], 3, pos2, NULL, uv2);
	g_model.face_count = 3;
	g_model.faces[0] = f[0]; g_model.faces[1] = f[1]; g_model.faces[2] = f[2];
	s = mikk_edit_create(3, f, 180.0f, NULL);
	TASK_CHECK(s != NULL);
	TASK_CHECK(compare_session(s, 180.0f, "degenerate"));
	mikk_edit_free(s);
	return 0;
}

/* ========================================================================= */
/* Group: dependencies                                                       */

/* Weld by equal attributes across different source faces, then split. */
static int case_dependencies_weld_split(void)
{
	MikkEditFace f[2];
	MikkEditSession *s;
	const float pos[9] = { 0,0,0, 2,0,0, 1,1,0 };
	const float uv[6] = { 0,0, 1,0, 0.5f,1 };
	MikkEditUpdate u;
	set_face(&f[0], 3, pos, NULL, uv);
	set_face(&f[1], 3, pos, NULL, uv);	/* fully welded with face 0 */
	g_model.face_count = 2;
	g_model.faces[0] = f[0]; g_model.faces[1] = f[1];
	s = mikk_edit_create(2, f, 180.0f, NULL);
	TASK_CHECK(s != NULL);
	/* split: move face 1's source corner 0 UV away from face 0 */
	memset(&u, 0, sizeof(u));
	u.face = 1;
	u.value = f[1];
	u.value.uv[0][0] += 0.3f;
	f[1] = u.value;
	g_model.faces[1] = f[1];
	task_trace_reset();
	TASK_CHECK(mikk_edit_update(s, &u, 1));
	TASK_CHECK(compare_session(s, 180.0f, "weld"));
	TASK_CHECK(trace_matches(mikk_edit_last_update(s), 1));
	mikk_edit_free(s);
	return 0;
}

/* Change the donor of a position-degenerate corner. */
static int case_dependencies_degenerate_donor(void)
{
	MikkEditFace f[3];
	MikkEditSession *s;
	const float pos0[9] = { 0,0,0, 1,0,0, 0,1,0 };
	const float uv0[6] = { 0,0, 1,0, 0,1 };
	const float pos1[9] = { 2,0,0, 3,0,0, 2,1,0 };
	const float uv1[6] = { 0,0, 1,0, 0,1 };
	const float pos2[9] = { 4,0,0, 4,0,0, 4,1,0 };	/* degenerate */
	const float uv2[6] = { 0.2f,0, 0.4f,0, 0.3f,1 };
	MikkEditUpdate u;
	set_face(&f[0], 3, pos0, NULL, uv0);
	set_face(&f[1], 3, pos1, NULL, uv1);
	set_face(&f[2], 3, pos2, NULL, uv2);
	g_model.face_count = 3;
	g_model.faces[0] = f[0]; g_model.faces[1] = f[1]; g_model.faces[2] = f[2];
	s = mikk_edit_create(3, f, 180.0f, NULL);
	TASK_CHECK(s != NULL);
	/* move the donor triangle's UV; the degenerate corner must follow */
	memset(&u, 0, sizeof(u));
	u.face = 0;
	u.value = f[0];
	u.value.uv[2][1] = 0.85f;
	f[0] = u.value;
	g_model.faces[0] = f[0];
	task_trace_reset();
	TASK_CHECK(mikk_edit_update(s, &u, 1));
	TASK_CHECK(compare_session(s, 180.0f, "degen-donor"));
	TASK_CHECK(trace_matches(mikk_edit_last_update(s), 1));
	mikk_edit_free(s);
	return 0;
}

/* Change a quad's diagonal by moving UVs (quad split change). */
static int case_dependencies_quad_split(void)
{
	MikkEditFace f[1];
	MikkEditSession *s;
	const float pos[12] = { 0,0,0, 1,0,0, 1,1,0, 0,1,0 };
	const float uv[8] = { 0,0, 1,0, 1,1, 0,1 };
	MikkEditUpdate u;
	set_face(&f[0], 4, pos, NULL, uv);
	g_model.face_count = 1;
	g_model.faces[0] = f[0];
	s = mikk_edit_create(1, f, 180.0f, NULL);
	TASK_CHECK(s != NULL);
	memset(&u, 0, sizeof(u));
	u.face = 0;
	u.value = f[0];
	u.value.uv[2][0] = 0.1f;
	u.value.uv[2][1] = 0.1f;
	f[0] = u.value;
	g_model.faces[0] = f[0];
	task_trace_reset();
	TASK_CHECK(mikk_edit_update(s, &u, 1));
	TASK_CHECK(compare_session(s, 180.0f, "quad-split"));
	TASK_CHECK(trace_matches(mikk_edit_last_update(s), 1));
	mikk_edit_free(s);
	return 0;
}

/* Multiple edits in sequence keep the session equal to a full rebuild. */
static int case_dependencies_sequence(void)
{
	MikkEditFace f[4];
	MikkEditSession *s;
	int i;
	const float base[12] = { 0,0,0, 1,0,0, 1,1,0, 0,1,0 };
	const float uv[8] = { 0,0, 1,0, 1,1, 0,1 };
	for (i = 0; i < 4; ++i) {
		float p[12];
		int k;
		for (k = 0; k < 12; k += 3) {
			p[k] = base[k] + (float)i;
			p[k + 1] = base[k + 1];
			p[k + 2] = base[k + 2];
		}
		set_face(&f[i], 4, p, NULL, uv);
	}
	g_model.face_count = 4;
	for (i = 0; i < 4; ++i) g_model.faces[i] = f[i];
	s = mikk_edit_create(4, f, 180.0f, NULL);
	TASK_CHECK(s != NULL);
	for (i = 0; i < 4; ++i) {
		MikkEditUpdate u;
		memset(&u, 0, sizeof(u));
		u.face = i;
		u.value = f[i];
		u.value.uv[0][0] += 0.05f * (float)(i + 1);
		f[i] = u.value;
		g_model.faces[i] = f[i];
		task_trace_reset();
		TASK_CHECK(mikk_edit_update(s, &u, 1));
		TASK_CHECK(compare_session(s, 180.0f, "sequence"));
		TASK_CHECK(trace_matches(mikk_edit_last_update(s), 1));
	}
	mikk_edit_free(s);
	return 0;
}

/* ========================================================================= */
/* Group: locality                                                           */

static int case_locality_grid(void)
{
	static MikkEditFace faces[64 * 64];
	static const float pos0[12] = { 1,0,0 };
	MikkEditSession *s;
	MikkEditUpdate u;
	const MikkEditStats *stats;
	int center = 32 * 64 + 32;
	(void)pos0;
	build_grid_64(faces);
	g_model.face_count = 64 * 64;
	memcpy(g_model.faces, faces, sizeof(MikkEditFace) * (size_t)g_model.face_count);
	s = mikk_edit_create(g_model.face_count, faces, 180.0f, NULL);
	TASK_CHECK(s != NULL);
	TASK_CHECK(compare_session(s, 180.0f, "grid-create"));

	memset(&u, 0, sizeof(u));
	u.face = center;
	u.value = faces[center];
	u.value.uv[0][0] += 1.0f / 1024.0f;
	faces[center] = u.value;
	g_model.faces[center] = faces[center];
	task_trace_reset();
	TASK_CHECK(mikk_edit_update(s, &u, 1));
	stats = mikk_edit_last_update(s);
	TASK_CHECK(stats != NULL);
	TASK_CHECK(stats->evaluated_count <= 96);
	TASK_CHECK(stats->evaluated_count > 0);
	TASK_CHECK(trace_matches(stats, 1));
	/* every corner independently matches the full rebuild */
	TASK_CHECK(compare_session(s, 180.0f, "grid-update"));
	mikk_edit_free(s);
	return 0;
}

static int case_locality_isolated(void)
{
	static MikkEditFace faces[1024];
	MikkEditSession *s;
	MikkEditUpdate u;
	const MikkEditStats *stats;
	build_isolated_1024(faces);
	g_model.face_count = 1024;
	memcpy(g_model.faces, faces, sizeof(MikkEditFace) * 1024);
	s = mikk_edit_create(1024, faces, 180.0f, NULL);
	TASK_CHECK(s != NULL);
	TASK_CHECK(compare_session(s, 180.0f, "iso-create"));

	memset(&u, 0, sizeof(u));
	u.face = 512;
	u.value = faces[512];
	u.value.uv[0][0] += 0.25f;
	faces[512] = u.value;
	g_model.faces[512] = faces[512];
	task_trace_reset();
	TASK_CHECK(mikk_edit_update(s, &u, 1));
	stats = mikk_edit_last_update(s);
	TASK_CHECK(stats != NULL);
	TASK_CHECK(stats->evaluated_count <= 8);
	TASK_CHECK(stats->evaluated_count > 0);
	TASK_CHECK(trace_matches(stats, 1));
	TASK_CHECK(compare_session(s, 180.0f, "iso-update"));
	mikk_edit_free(s);
	return 0;
}

/* Many scattered single edits keep working and stay local in the isolated
 * mesh; the trace must always equal the reported evaluated set. */
static int case_locality_scattered(void)
{
	static MikkEditFace faces[1024];
	MikkEditSession *s;
	int i;
	build_isolated_1024(faces);
	g_model.face_count = 1024;
	memcpy(g_model.faces, faces, sizeof(MikkEditFace) * 1024);
	s = mikk_edit_create(1024, faces, 180.0f, NULL);
	TASK_CHECK(s != NULL);
	TASK_CHECK(compare_session(s, 180.0f, "scattered-create"));
	for (i = 0; i < 8; ++i) {
		int face = 17 + 101 * i;
		MikkEditUpdate u;
		const MikkEditStats *stats;
		memset(&u, 0, sizeof(u));
		u.face = face;
		u.value = faces[face];
		u.value.uv[1][1] += 0.03f * (float)(i + 1);
		faces[face] = u.value;
		g_model.faces[face] = faces[face];
		task_trace_reset();
		TASK_CHECK(mikk_edit_update(s, &u, 1));
		stats = mikk_edit_last_update(s);
		TASK_CHECK(stats->evaluated_count <= 8);
		TASK_CHECK(trace_matches(stats, 1));
		TASK_CHECK(trace_matches(stats, 0));
	}
	TASK_CHECK(compare_session(s, 180.0f, "scattered"));
	mikk_edit_free(s);
	return 0;
}

/* ========================================================================= */
/* Group: transaction                                                        */

static int case_transaction_invalid(void)
{
	MikkEditFace f[2];
	MikkEditSession *s;
	MikkEditUpdate u, uu[2];
	MikkEditTangent snapshot[8], after[8];
	const MikkEditStats *stats_before, *stats_after;
	const float pos0[9] = { 0,0,0, 1,0,0, 0,1,0 };
	const float uv0[6] = { 0,0, 1,0, 0,1 };
	const float pos1[9] = { 2,0,0, 3,0,0, 2,1,0 };
	const float uv1[6] = { 0,0, 1,0, 0,1 };
	int i;
	set_face(&f[0], 3, pos0, NULL, uv0);
	set_face(&f[1], 3, pos1, NULL, uv1);
	g_model.face_count = 2;
	g_model.faces[0] = f[0]; g_model.faces[1] = f[1];
	s = mikk_edit_create(2, f, 180.0f, NULL);
	TASK_CHECK(s != NULL);
	TASK_CHECK(compare_session(s, 180.0f, "txn-create"));
	for (i = 0; i < 8; ++i) snapshot[i] = (MikkEditTangent){0};
	for (i = 0; i < 2; ++i) {
		int c;
		for (c = 0; c < f[i].count; ++c) TASK_CHECK(mikk_edit_get(s, i, c, &snapshot[i * 4 + c]));
	}
	stats_before = mikk_edit_last_update(s);

	/* invalid normal */
	memset(&u, 0, sizeof(u));
	u.face = 0; u.value = f[0]; u.value.normal[1][2] = 3.0f;
	TASK_CHECK(!mikk_edit_update(s, &u, 1));
	/* corner count change */
	memset(&u, 0, sizeof(u));
	u.face = 0; u.value = f[0]; u.value.count = 4;
	TASK_CHECK(!mikk_edit_update(s, &u, 1));
	/* out-of-range face */
	memset(&u, 0, sizeof(u));
	u.face = 9; u.value = f[0];
	TASK_CHECK(!mikk_edit_update(s, &u, 1));
	/* invalid entry hidden behind a later valid one for the same face */
	memset(uu, 0, sizeof(uu));
	uu[0].face = 0; uu[0].value = f[0]; uu[0].value.uv[0][0] = 1.0f / 0.0f;
	uu[1].face = 0; uu[1].value = f[0]; uu[1].value.uv[0][0] += 0.25f;
	TASK_CHECK(!mikk_edit_update(s, uu, 2));

	/* snapshot / stats unchanged */
	for (i = 0; i < 2; ++i) {
		int c;
		for (c = 0; c < f[i].count; ++c) {
			TASK_CHECK(mikk_edit_get(s, i, c, &after[i * 4 + c]));
			TASK_CHECK(memcmp(&after[i * 4 + c], &snapshot[i * 4 + c], sizeof(MikkEditTangent)) == 0);
		}
	}
	stats_after = mikk_edit_last_update(s);
	TASK_CHECK(stats_after->evaluated_count == stats_before->evaluated_count);
	TASK_CHECK(stats_after->published_count == stats_before->published_count);

	/* a valid update still works afterwards */
	memset(&u, 0, sizeof(u));
	u.face = 1; u.value = f[1]; u.value.uv[0][0] += 0.1f;
	f[1] = u.value; g_model.faces[1] = f[1];
	task_trace_reset();
	TASK_CHECK(mikk_edit_update(s, &u, 1));
	TASK_CHECK(compare_session(s, 180.0f, "txn-recover"));
	TASK_CHECK(trace_matches(mikk_edit_last_update(s), 1));
	mikk_edit_free(s);
	return 0;
}

static int case_transaction_noop(void)
{
	MikkEditFace f[2];
	MikkEditSession *s;
	MikkEditUpdate u;
	const MikkEditStats *stats;
	const float pos0[9] = { 0,0,0, 1,0,0, 0,1,0 };
	const float uv0[6] = { 0,0, 1,0, 0,1 };
	int i;
	set_face(&f[0], 3, pos0, NULL, uv0);
	set_face(&f[1], 3, pos0, NULL, uv0);
	g_model.face_count = 2;
	g_model.faces[0] = f[0]; g_model.faces[1] = f[1];
	s = mikk_edit_create(2, f, 180.0f, NULL);
	TASK_CHECK(s != NULL);

	/* empty batch */
	task_trace_reset();
	TASK_CHECK(mikk_edit_update(s, NULL, 0));
	stats = mikk_edit_last_update(s);
	TASK_CHECK(stats->evaluated_count == 0 && stats->published_count == 0);
	TASK_CHECK(unique_trace_count() == 0);

	/* identical record (byte-equal values) */
	memset(&u, 0, sizeof(u));
	u.face = 0; u.value = f[0];
	u.value.uv[0][0] = f[0].uv[0][0] + 0.0f;	/* +0 == -0 semantics preserved */
	task_trace_reset();
	TASK_CHECK(mikk_edit_update(s, &u, 1));
	stats = mikk_edit_last_update(s);
	TASK_CHECK(stats->evaluated_count == 0 && stats->published_count == 0);
	TASK_CHECK(unique_trace_count() == 0);

	/* duplicate face numbers: last wins */
	{
		MikkEditUpdate uu[2];
		memset(uu, 0, sizeof(uu));
		uu[0].face = 0; uu[0].value = f[0]; uu[0].value.uv[0][0] += 0.1f;
		uu[1].face = 0; uu[1].value = f[0]; uu[1].value.uv[0][0] += 0.2f;
		f[0] = uu[1].value; g_model.faces[0] = f[0];
		task_trace_reset();
		TASK_CHECK(mikk_edit_update(s, uu, 2));
		TASK_CHECK(compare_session(s, 180.0f, "txn-dup"));
	}
	/* get rejects invalid corners/faces unchanged */
	{
		MikkEditTangent t;
		t.mag_s = 123.0f;
		TASK_CHECK(!mikk_edit_get(s, 0, 3, &t));
		TASK_CHECK(t.mag_s == 123.0f);
		TASK_CHECK(!mikk_edit_get(s, 7, 0, &t));
		TASK_CHECK(t.mag_s == 123.0f);
	}
	(void)i;
	mikk_edit_free(s);
	return 0;
}

static int case_transaction_alloc_failure(void)
{
	static MikkEditFace f[4];
	FailAlloc fa;
	MikkEditAllocator alloc;
	MikkEditSession *s;
	MikkEditUpdate u;
	MikkEditTangent before[16], after[16];
	const MikkEditStats *stats_before;
	int i, ok = 0;
	for (i = 0; i < 4; ++i) {
		float p[9] = { (float)i * 2, 0, 0, (float)i * 2 + 1, 0, 0, (float)i * 2, 1, 0 };
		float uv[6] = { 0,0, 1,0, 0.5f,1 };
		set_face(&f[i], 3, p, NULL, uv);
	}
	g_model.face_count = 4;
	for (i = 0; i < 4; ++i) g_model.faces[i] = f[i];
	fa.fail_at = -1; fa.calls = 0; fa.live = 0;
	alloc.userdata = &fa; alloc.allocate = fail_alloc; alloc.release = fail_release;
	s = mikk_edit_create(4, f, 180.0f, &alloc);
	TASK_CHECK(s != NULL);
	TASK_CHECK(compare_session(s, 180.0f, "alloc-create"));

	memset(&u, 0, sizeof(u));
	u.face = 0; u.value = f[0]; u.value.uv[0][0] += 0.2f;
	for (i = 0; i < 4; ++i) {
		int c;
		for (c = 0; c < f[i].count; ++c) TASK_CHECK(mikk_edit_get(s, i, c, &before[i * 4 + c]));
	}
	stats_before = mikk_edit_last_update(s);

	/* try failing at successive allocation indices until an update fails */
	{
		long k;
		for (k = 1; k < 40; ++k) {
			fa.fail_at = k; fa.calls = 0;
			if (!mikk_edit_update(s, &u, 1)) {
				int q;
				for (q = 0; q < 4; ++q) {
					int c;
					for (c = 0; c < f[q].count; ++c) {
						TASK_CHECK(mikk_edit_get(s, q, c, &after[q * 4 + c]));
						TASK_CHECK(memcmp(&after[q * 4 + c], &before[q * 4 + c], sizeof(MikkEditTangent)) == 0);
					}
				}
				TASK_CHECK(mikk_edit_last_update(s)->evaluated_count == stats_before->evaluated_count);
				TASK_CHECK(mikk_edit_last_update(s)->published_count == stats_before->published_count);
				ok = 1;
				break;
			}
		}
	}
	TASK_CHECK(ok);
	fa.fail_at = -1;
	/* recovery */
	task_trace_reset();
	TASK_CHECK(mikk_edit_update(s, &u, 1));
	f[0] = u.value; g_model.faces[0] = f[0];
	TASK_CHECK(compare_session(s, 180.0f, "alloc-recover"));
	mikk_edit_free(s);
	TASK_CHECK(fa.live == 0);
	return 0;
}

/* ========================================================================= */
/* registration                                                              */

#define CASE(group, name) { #group, #name, case_##group##_##name }

const struct task_case task_cases[] = {
	CASE(equivalence, basic),
	CASE(equivalence, mirror),
	CASE(equivalence, threshold),
	CASE(equivalence, degenerate),
	CASE(dependencies, weld_split),
	CASE(dependencies, degenerate_donor),
	CASE(dependencies, quad_split),
	CASE(dependencies, sequence),
	CASE(locality, grid),
	CASE(locality, isolated),
	CASE(locality, scattered),
	CASE(transaction, invalid),
	CASE(transaction, noop),
	CASE(transaction, alloc_failure)
};
const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
