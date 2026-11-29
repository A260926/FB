/**
 *  mikktspace_edit.c
 *
 *  Incremental, editable tangent-space session.
 *
 *  The session owns an editable copy of every face record and of every emitted
 *  corner tangent.  A successful update replaces whole face records and
 *  re-evaluates only the local welding/adjacency/group closure affected by the
 *  change, calling the shared production stages of mikktspace.c for every
 *  derivative, quad-diagonal decision, corner contribution and quad average.
 *  It never re-derives an approximating tangent algorithm.
 *
 *  This file is an addition to the original MikkTSpace distribution (see
 *  README.md).  The original mikktspace.h/.c remain source and ABI compatible.
 */

#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <float.h>
#include <limits.h>

#include "mikktspace_edit.h"
#include "mikktspace_edit_internal.h"

/* Tracing hook supplied by the build (-DMIKK_EDIT_TRACE=mikk_edit_trace_face). */
#ifndef MIKK_EDIT_TRACE
#define MIKK_EDIT_TRACE(original_face) ((void)0)
#endif

#ifndef M_PI
#define M_PI 3.1415926535897932384626433832795
#endif

#define ED_MAX(a,b) ((a) > (b) ? (a) : (b))
#define ED_MIN(a,b) ((a) < (b) ? (a) : (b))

/* ------------------------------------------------------------------------- */
/* vector helpers (same arithmetic as mikktspace.c)                          */

static MikkCoreVec3 ed_v3(float x, float y, float z)
{
	MikkCoreVec3 r; r.x = x; r.y = y; r.z = z; return r;
}
static MikkCoreVec3 ed_vadd(MikkCoreVec3 a, MikkCoreVec3 b)
{
	return ed_v3(a.x + b.x, a.y + b.y, a.z + b.z);
}
static MikkCoreVec3 ed_vscale(float s, MikkCoreVec3 v)
{
	return ed_v3(s * v.x, s * v.y, s * v.z);
}
static float ed_vdot(MikkCoreVec3 a, MikkCoreVec3 b)
{
	return a.x*b.x + a.y*b.y + a.z*b.z;
}
static float ed_lensq(MikkCoreVec3 v)
{
	return v.x*v.x + v.y*v.y + v.z*v.z;
}
static int ed_notzero(float f) { return fabsf(f) > FLT_MIN; }
static int ed_vnotzero(MikkCoreVec3 v)
{
	return ed_notzero(v.x) || ed_notzero(v.y) || ed_notzero(v.z);
}
static MikkCoreVec3 ed_normalize(MikkCoreVec3 v)
{
	return ed_vscale(1.0f / sqrtf(ed_lensq(v)), v);
}
static int ed_veq(MikkCoreVec3 a, MikkCoreVec3 b)
{
	return a.x == b.x && a.y == b.y && a.z == b.z;
}

static MikkEditTangent ed_identity(void)
{
	MikkEditTangent t;
	memset(&t, 0, sizeof(t));
	t.tangent[0] = 1.0f;
	t.bitangent[1] = 1.0f;
	t.mag_s = 1.0f;
	t.mag_t = 1.0f;
	t.orientation = 0;
	return t;
}

/* ------------------------------------------------------------------------- */
/* session state                                                             */

typedef struct {
	int org_face;
	unsigned char v[3];		/* face corner index at each triangle position */
	MikkCoreTriInfo d;		/* derivative / magnitudes / orientation       */
	int degen;				/* MARK_DEGENERATE (position degenerate)        */
	int gwa;				/* GROUP_WITH_ANY (bad texture derivatives)     */
	int qod;				/* QUAD_ONE_DEGEN_TRI                           */
	int orient;				/* effective ORIENT_PRESERVING bit              */
	int nbr[3];				/* edge neighbour tri index (good region) or -1 */
} EditTri;

typedef struct {
	int slot;				/* first slot of this welded id or -1           */
	int next;				/* hash chain next welded id or -1              */
} EditWidEntry;

struct MikkEditSession {
	MikkEditAllocator alloc;	/* release==NULL => libc                        */
	int face_count;
	int tri_count;
	int slot_count;			/* 4 * face_count                              */
	float thres_cos;

	MikkEditFace *faces;		/* [face_count]                                */
	int *face_tri0;			/* [face_count]                                */
	int *face_ntri;			/* [face_count]                                */

	EditTri *tris;				/* [tri_count]                                 */
	MikkEditTangent *out;		/* [slot_count] committed corner results       */

	/* welded-vertex table: one welded id per distinct attribute key */
	int wid_cap;				/* slot_count                                  */
	float *wid_key;			/* [wid_cap][8]                                */
	EditWidEntry *wid;			/* [wid_cap]                                   */
	int wid_serial;
	int *wid_free;			/* [wid_cap]                                   */
	int wid_free_n;

	/* hash map key -> welded id (open chaining over wid entries) */
	int *bucket;				/* [bucket_cap] head wid or -1                 */
	size_t bucket_cap;

	/* per-corner welded id + intrusive incidence lists per welded id */
	int *slot_wid;			/* [slot_count]                                */
	int *slot_next;			/* [slot_count]                                */
	int *slot_prev;			/* [slot_count]                                */

	/* scratch: per-triangle marks (epoch based) */
	int *cand_tri, *cand_pos;
	int *cand_ep; int cand_epoch;
	int *asg_ep; int asg_epoch;
	int *wo_orient; int *wo_ep; int wo_epoch;
	int *grp_tri, *grp_pos, grp_n;
	int *sub_tri, sub_n;
	int *proj_os_idx;		/* unused placeholder */
	MikkCoreVec3 *proj_os, *proj_ot;
	int *que;

	/* scratch: per-slot shadow + touched set */
	int *slot_ep; int *slot_cnt; int slot_epoch;
	MikkEditTangent *shadow;
	int *touched; int touched_n;

	/* scratch: per-face marks */
	int *eval_ep; int eval_epoch; int eval_n;
	int *eval_list;
	int *pub_ep; int pub_epoch;
	int *pub_list;
	int *face_mark; int face_mark_epoch;
	int *face_last;
	int *uniq;
	int *changed;

	/* stats storage */
	MikkEditStats stats;
	int *stat_eval;
	int *stat_pub;
};

static void *ed_default_alloc(void *u, size_t n) { (void)u; return malloc(n ? n : 1); }
static void ed_default_free(void *u, void *p) { (void)u; free(p); }

static void *ed_alloc(MikkEditSession *s, size_t n)
{
	if (s->alloc.allocate) return s->alloc.allocate(s->alloc.userdata, n ? n : 1);
	return ed_default_alloc(NULL, n);
}
static void ed_free(MikkEditSession *s, void *p)
{
	if (!p) return;
	if (s->alloc.release) s->alloc.release(s->alloc.userdata, p);
	else ed_default_free(NULL, p);
}

/* ------------------------------------------------------------------------- */
/* attribute key                                                             */

static unsigned ed_fbits(float f)
{
	unsigned u;
	if (f == 0.0f) return 0u;
	memcpy(&u, &f, sizeof(u));
	return u;
}
static void ed_make_key(const MikkEditFace *f, int c, float k[8])
{
	k[0] = f->position[c][0]; k[1] = f->position[c][1]; k[2] = f->position[c][2];
	k[3] = f->normal[c][0];   k[4] = f->normal[c][1];   k[5] = f->normal[c][2];
	k[6] = f->uv[c][0];       k[7] = f->uv[c][1];
}
static unsigned ed_hash_key(const float k[8])
{
	unsigned h = 2166136261u;
	int i;
	for (i = 0; i < 8; ++i) {
		h ^= ed_fbits(k[i]);
		h *= 16777619u;
		h ^= h >> 13;
		h *= 0x5bd1e995u;
		h ^= h >> 15;
	}
	return h;
}
static int ed_key_eq(const float a[8], const float b[8])
{
	int i;
	for (i = 0; i < 8; ++i)
		if (!(a[i] == b[i])) return 0;
	return 1;
}

/* ------------------------------------------------------------------------- */
/* welded id table / hash map                                                */

static int ed_wid_lookup(const MikkEditSession *s, const float key[8])
{
	size_t b;
	int w;
	if (s->bucket_cap == 0) return -1;
	b = ed_hash_key(key) & (s->bucket_cap - 1);
	for (w = s->bucket[b]; w >= 0; w = s->wid[w].next)
		if (ed_key_eq(&s->wid_key[(size_t)w * 8], key)) return w;
	return -1;
}

static int ed_wid_create(MikkEditSession *s, const float key[8])
{
	int w;
	size_t b;
	if (s->wid_free_n > 0) w = s->wid_free[--s->wid_free_n];
	else if (s->wid_serial < s->wid_cap) w = s->wid_serial++;
	else return -1;
	memcpy(&s->wid_key[(size_t)w * 8], key, 8 * sizeof(float));
	s->wid[w].slot = -1;
	b = ed_hash_key(key) & (s->bucket_cap - 1);
	s->wid[w].next = s->bucket[b];
	s->bucket[b] = w;
	return w;
}

static int ed_wid_get_or_create(MikkEditSession *s, const float key[8])
{
	int w = ed_wid_lookup(s, key);
	if (w >= 0) return w;
	return ed_wid_create(s, key);
}

static void ed_wid_destroy(MikkEditSession *s, int w)
{
	size_t b;
	int *pp;
	if (w < 0) return;
	b = ed_hash_key(&s->wid_key[(size_t)w * 8]) & (s->bucket_cap - 1);
	pp = &s->bucket[b];
	while (*pp >= 0) {
		if (*pp == w) { *pp = s->wid[w].next; break; }
		pp = &s->wid[*pp].next;
	}
	s->wid[w].slot = -1;
	s->wid[w].next = -1;
	if (s->wid_free_n < s->wid_cap) s->wid_free[s->wid_free_n++] = w;
}

/* incidence linked list operations */
static void ed_inc_add(MikkEditSession *s, int wid, int slot)
{
	s->slot_prev[slot] = -1;
	s->slot_next[slot] = s->wid[wid].slot;
	if (s->wid[wid].slot >= 0) s->slot_prev[s->wid[wid].slot] = slot;
	s->wid[wid].slot = slot;
	s->slot_wid[slot] = wid;
}
static void ed_inc_remove(MikkEditSession *s, int slot)
{
	int wid = s->slot_wid[slot];
	int pv, nx;
	if (wid < 0) return;
	pv = s->slot_prev[slot];
	nx = s->slot_next[slot];
	if (pv >= 0) s->slot_next[pv] = nx;
	else s->wid[wid].slot = nx;
	if (nx >= 0) s->slot_prev[nx] = pv;
	s->slot_prev[slot] = s->slot_next[slot] = -1;
	s->slot_wid[slot] = -1;
}

/* ------------------------------------------------------------------------- */
/* quad split / face state                                                   */

static void ed_quad_split(const MikkEditFace *f, unsigned char va[3], unsigned char vb[3])
{
	/* The original passes positions in physical order 0..3 and UVs in physical
	 * order 0..3 to the diagonal rule; both components use the same `pos`
	 * argument, so pass the physical positions here. */
	MikkCoreVec3 pos[4];
	float uv[4][2];
	int c;
	for (c = 0; c < 4; ++c) {
		pos[c] = ed_v3(f->position[c][0], f->position[c][1], f->position[c][2]);
		uv[c][0] = f->uv[c][0]; uv[c][1] = f->uv[c][1];
	}
	if (mikk_core_quad_diag_02(pos, uv)) {
		va[0] = 0; va[1] = 1; va[2] = 2;
		vb[0] = 0; vb[1] = 2; vb[2] = 3;
	} else {
		va[0] = 0; va[1] = 1; va[2] = 3;
		vb[0] = 1; vb[1] = 2; vb[2] = 3;
	}
}

/* Positions in base position order (`base2`) for a face's quad diagonal tie
 * break.  In the original MakeIndex(f, k) maps a physical corner k to its
 * position only through that corner's own position, so base position k is
 * simply the physical corner k. */
static MikkCoreVec3 ed_face_pos(const MikkEditSession *s, int face, int corner)
{
	const float *p = s->faces[face].position[corner];
	return ed_v3(p[0], p[1], p[2]);
}

static int ed_tri_degenerate(const MikkEditSession *s, int t)
{
	const EditTri *tr = &s->tris[t];
	MikkCoreVec3 p0 = ed_face_pos(s, tr->org_face, tr->v[0]);
	MikkCoreVec3 p1 = ed_face_pos(s, tr->org_face, tr->v[1]);
	MikkCoreVec3 p2 = ed_face_pos(s, tr->org_face, tr->v[2]);
	return ed_veq(p0, p1) || ed_veq(p0, p2) || ed_veq(p1, p2);
}

static void ed_tri_deriv(const MikkEditSession *s, int t, MikkCoreTriInfo *out)
{
	const EditTri *tr = &s->tris[t];
	const MikkEditFace *f = &s->faces[tr->org_face];
	MikkCoreVec3 pos[3];
	float uv[3][2];
	int c;
	for (c = 0; c < 3; ++c) {
		const float *fp = f->position[tr->v[c]];
		const float *fu = f->uv[tr->v[c]];
		pos[c] = ed_v3(fp[0], fp[1], fp[2]);
		uv[c][0] = fu[0]; uv[c][1] = fu[1];
	}
	mikk_core_tri_info(pos, uv, out);
}

static void ed_trace_face(MikkEditSession *s, int face)
{
	MIKK_EDIT_TRACE(face);
	if (s->eval_ep[face] != s->eval_epoch) {
		s->eval_ep[face] = s->eval_epoch;
		s->eval_list[s->eval_n++] = face;
	}
}

/* Recompute a face's subtriangle structure and derivative state from its
 * current face record.  Mirrors GenerateInitialVerticesIndexList's diagonal
 * rule and InitTriInfo's derivative + healthy-quad orientation forcing. */
static void ed_recompute_face_state(MikkEditSession *s, int face)
{
	MikkEditFace *f = &s->faces[face];
	int base = s->face_tri0[face];
	int ntri = s->face_ntri[face];
	int i;
	EditTri *ta = &s->tris[base];

	ta->org_face = face;
	if (ntri == 1) {
		ta->v[0] = 0; ta->v[1] = 1; ta->v[2] = 2;
		ta->nbr[0] = ta->nbr[1] = ta->nbr[2] = -1;
	} else {
		unsigned char va[3], vb[3];
		EditTri *tb = &s->tris[base + 1];
		tb->org_face = face;
		ed_quad_split(f, va, vb);
		memcpy(ta->v, va, 3);
		memcpy(tb->v, vb, 3);
		ta->nbr[0] = ta->nbr[1] = ta->nbr[2] = -1;
		tb->nbr[0] = tb->nbr[1] = tb->nbr[2] = -1;
	}

	for (i = 0; i < ntri; ++i) {
		EditTri *tr = &s->tris[base + i];
		tr->qod = 0;
		tr->degen = ed_tri_degenerate(s, base + i);
		if (!tr->degen) {
			ed_tri_deriv(s, base + i, &tr->d);
			tr->gwa = tr->d.group_with_any;
			tr->orient = tr->d.orient_preserving;
		} else {
			memset(&tr->d, 0, sizeof(tr->d));
			tr->gwa = 0;
			tr->orient = 0;
		}
	}
	ed_trace_face(s, face);

	if (ntri == 2) {
		EditTri *a = &s->tris[base];
		EditTri *b = &s->tris[base + 1];
		if (!a->degen && !b->degen && a->orient != b->orient) {
			int first_is_a;
			if (b->gwa) {
				first_is_a = 1;
			} else {
				MikkCoreVec3 pa[3], pb[3];
				float ua[3][2], ub[3][2];
				int c;
				for (c = 0; c < 3; ++c) {
					const float *fp = f->position[a->v[c]];
					const float *fu = f->uv[a->v[c]];
					pa[c] = ed_v3(fp[0], fp[1], fp[2]);
					ua[c][0] = fu[0]; ua[c][1] = fu[1];
					fp = f->position[b->v[c]];
					fu = f->uv[b->v[c]];
					pb[c] = ed_v3(fp[0], fp[1], fp[2]);
					ub[c][0] = fu[0]; ub[c][1] = fu[1];
				}
				(void)pa; (void)pb;
				first_is_a = (mikk_core_tex_area(ua) >= mikk_core_tex_area(ub));
			}
			if (first_is_a) b->orient = a->orient;
			else a->orient = b->orient;
		}
		if (a->degen != b->degen) {
			a->qod = 1;
			b->qod = 1;
		}
	}
}

/* ------------------------------------------------------------------------- */
/* triangle position of a welded id                                          */

static int ed_tri_pos_of_wid(const MikkEditSession *s, int t, int wid)
{
	const EditTri *tr = &s->tris[t];
	int p;
	for (p = 0; p < 3; ++p)
		if (s->slot_wid[(size_t)tr->org_face * 4 + tr->v[p]] == wid) return p;
	return -1;
}

static MikkCoreVec3 ed_tri_pos(const MikkEditSession *s, int t, int p)
{
	const EditTri *tr = &s->tris[t];
	return ed_face_pos(s, tr->org_face, tr->v[p]);
}
static MikkCoreVec3 ed_tri_normal(const MikkEditSession *s, int t, int p)
{
	const EditTri *tr = &s->tris[t];
	const float *n = s->faces[tr->org_face].normal[tr->v[p]];
	return ed_v3(n[0], n[1], n[2]);
}

/* ------------------------------------------------------------------------- */
/* edge pairing (mirrors BuildNeighborsFast/Slow greedy rule)               */

typedef struct { int tri; int edge; int dir; } EdEdgeTri;

/* Compare by triangle index (post-reorder relative order preserved). */
static int ed_cmp_edgetri(const void *pa, const void *pb)
{
	const EdEdgeTri *a = (const EdEdgeTri *)pa;
	const EdEdgeTri *b = (const EdEdgeTri *)pb;
	if (a->tri < b->tri) return -1;
	if (a->tri > b->tri) return 1;
	return 0;
}

/* Re-pair all good triangles on the undirected edge {u,v} (u<v). */
static void ed_pair_edge(MikkEditSession *s, int u, int v, EdEdgeTri *tmp)
{
	int n = 0, i, j;
	int slot;

	s->cand_epoch++;
	if (s->cand_epoch == 0) {
		memset(s->cand_ep, 0, sizeof(int) * (size_t)s->tri_count);
		s->cand_epoch = 1;
	}

	/* collect from both endpoints so either welded corner may be `u` */
	{
		int ends[2], ei;
		ends[0] = u; ends[1] = v;
		for (ei = 0; ei < 2; ++ei) {
			int w = ends[ei];
			if (w < 0 || (size_t)w >= (size_t)s->wid_cap) continue;
			for (slot = s->wid[w].slot; slot >= 0; slot = s->slot_next[slot]) {
				int face = slot >> 2;
				int corner = slot & 3;
				int base = s->face_tri0[face];
				int nt = s->face_ntri[face];
				int k;
				for (k = 0; k < nt; ++k) {
					int t = base + k;
					EditTri *tr = &s->tris[t];
					int c;
					if (tr->degen) continue;
					for (c = 0; c < 3; ++c) if (tr->v[c] == corner) break;
					if (c >= 3) continue;
					{
						int p;
						for (p = 0; p < 3; ++p) {
							int wa = s->slot_wid[(size_t)face * 4 + tr->v[p]];
							int wb = s->slot_wid[(size_t)face * 4 + tr->v[(p + 1) % 3]];
							if ((wa == u && wb == v) || (wa == v && wb == u)) {
								int dir = (wa == u) ? 1 : -1;
								if (s->cand_ep[t] != s->cand_epoch) {
									s->cand_ep[t] = s->cand_epoch;
									tmp[n].tri = t; tmp[n].edge = p; tmp[n].dir = dir;
									++n;
								}
								break;
							}
						}
					}
				}
			}
		}
	}

	/* clear neighbour slots for the collected triangles */
	for (i = 0; i < n; ++i)
		s->tris[tmp[i].tri].nbr[tmp[i].edge] = -1;

	qsort(tmp, (size_t)n, sizeof(EdEdgeTri), ed_cmp_edgetri);

	for (i = 0; i < n; ++i) {
		if (s->tris[tmp[i].tri].nbr[tmp[i].edge] != -1) continue;
		for (j = i + 1; j < n; ++j) {
			if (tmp[j].dir == tmp[i].dir) continue;
			if (s->tris[tmp[j].tri].nbr[tmp[j].edge] != -1) continue;
			s->tris[tmp[i].tri].nbr[tmp[i].edge] = tmp[j].tri;
			s->tris[tmp[j].tri].nbr[tmp[j].edge] = tmp[i].tri;
			break;
		}
	}
}

/* ------------------------------------------------------------------------- */
/* per-slot shadow writes                                                    */

static void ed_slot_prepare(MikkEditSession *s, int slot)
{
	if (s->slot_ep[slot] != s->slot_epoch) {
		s->slot_ep[slot] = s->slot_epoch;
		s->slot_cnt[slot] = 0;
		s->shadow[slot] = ed_identity();
		s->touched[s->touched_n++] = slot;
	}
}

static void ed_slot_add(MikkEditSession *s, int slot, const MikkEditTangent *val)
{
	ed_slot_prepare(s, slot);
	if (s->slot_cnt[slot] == 0) {
		s->shadow[slot] = *val;
		s->slot_cnt[slot] = 1;
	} else if (s->slot_cnt[slot] == 1) {
		/* quad average: AvgTSpace(existing, new) */
		MikkEditTangent prev = s->shadow[slot];
		MikkCoreVec3 ao = ed_v3(prev.tangent[0], prev.tangent[1], prev.tangent[2]);
		MikkCoreVec3 at = ed_v3(prev.bitangent[0], prev.bitangent[1], prev.bitangent[2]);
		MikkCoreVec3 bo = ed_v3(val->tangent[0], val->tangent[1], val->tangent[2]);
		MikkCoreVec3 bt = ed_v3(val->bitangent[0], val->bitangent[1], val->bitangent[2]);
		float ms = prev.mag_s, mt = prev.mag_t;
		MikkEditTangent r;
		mikk_core_avg_tspace(&ms, &ao, &mt, &at, val->mag_s, bo, val->mag_t, bt);
		r.mag_s = ms; r.mag_t = mt;
		r.tangent[0] = ao.x; r.tangent[1] = ao.y; r.tangent[2] = ao.z;
		r.bitangent[0] = at.x; r.bitangent[1] = at.y; r.bitangent[2] = at.z;
		r.orientation = prev.orientation;
		s->shadow[slot] = r;
		s->slot_cnt[slot] = 2;
	} else {
		s->shadow[slot] = *val;
	}
}

static void ed_slot_force(MikkEditSession *s, int slot, const MikkEditTangent *val)
{
	ed_slot_prepare(s, slot);
	s->shadow[slot] = *val;
	s->slot_cnt[slot] = 3;
}

static MikkEditTangent ed_slot_current(const MikkEditSession *s, int slot)
{
	if (s->slot_ep[slot] == s->slot_epoch) return s->shadow[slot];
	return s->out[slot];
}

/* ------------------------------------------------------------------------- */
/* evaluation of a selected member set (mirrors EvalTspace)                  */

static MikkEditTangent ed_eval_members(MikkEditSession *s, int wid, int orient,
                                       const int *members, int nmembers)
{
	MikkEditTangent res;
	int i;
	MikkCoreVec3 accOs = ed_v3(0, 0, 0), accOt = ed_v3(0, 0, 0);
	float ms = 0, mt = 0, angle_sum = 0;

	for (i = 0; i < nmembers; ++i) {
		int t = members[i];
		EditTri *tr = &s->tris[t];
		MikkCoreContrib cb;
		MikkCoreVec3 n;
		int p;
		if (tr->gwa) continue;
		p = ed_tri_pos_of_wid(s, t, wid);
		if (p < 0) continue;
		n = ed_tri_normal(s, t, p);
		mikk_core_eval_contrib(&tr->d, n,
		                       ed_tri_pos(s, t, (p > 0) ? (p - 1) : 2),
		                       ed_tri_pos(s, t, p),
		                       ed_tri_pos(s, t, (p < 2) ? (p + 1) : 0),
		                       &cb);
		accOs = ed_vadd(accOs, ed_vscale(cb.angle, cb.vOs));
		accOt = ed_vadd(accOt, ed_vscale(cb.angle, cb.vOt));
		ms += cb.angle * cb.mag_s;
		mt += cb.angle * cb.mag_t;
		angle_sum += cb.angle;
	}
	if (ed_vnotzero(accOs)) accOs = ed_normalize(accOs);
	if (ed_vnotzero(accOt)) accOt = ed_normalize(accOt);
	if (angle_sum > 0) { ms /= angle_sum; mt /= angle_sum; }

	res.tangent[0] = accOs.x; res.tangent[1] = accOs.y; res.tangent[2] = accOs.z;
	res.bitangent[0] = accOt.x; res.bitangent[1] = accOt.y; res.bitangent[2] = accOt.z;
	res.mag_s = ms; res.mag_t = mt; res.orientation = orient;
	return res;
}

static int ed_cmp_int(const void *pa, const void *pb)
{
	int a = *(const int *)pa, b = *(const int *)pb;
	return (a > b) - (a < b);
}
static int ed_cmp_intpair(const void *pa, const void *pb)
{
	const int *a = (const int *)pa;
	const int *b = (const int *)pb;
	if (a[0] != b[0]) return (a[0] > b[0]) - (a[0] < b[0]);
	return (a[1] > b[1]) - (a[1] < b[1]);
}

/* working orientation for the current key (GWA mutation aware) */
static int ed_wo_get(MikkEditSession *s, int t)
{
	if (s->wo_ep[t] == s->wo_epoch) return s->wo_orient[t];
	return s->tris[t].orient;
}
static void ed_wo_set(MikkEditSession *s, int t, int o)
{
	s->wo_ep[t] = s->wo_epoch;
	s->wo_orient[t] = o;
}

/* Phase 1: evaluate all good triangles carrying welded id `wid`. */
static void ed_process_key_good(MikkEditSession *s, int wid)
{
	int nc = 0, ci, si;
	MikkCoreVec3 nK;

	if (wid < 0 || (size_t)wid >= (size_t)s->wid_cap) return;

	/* gather candidate (non-degenerate) triangles carrying wid */
	s->cand_epoch++;
	if (s->cand_epoch == 0) { memset(s->cand_ep, 0, sizeof(int) * (size_t)s->tri_count); s->cand_epoch = 1; }
	{
		int slot;
		for (slot = s->wid[wid].slot; slot >= 0; slot = s->slot_next[slot]) {
			int face = slot >> 2;
			int corner = slot & 3;
			int base = s->face_tri0[face];
			int nt = s->face_ntri[face];
			int k, c;
			for (k = 0; k < nt; ++k) {
				int t = base + k;
				EditTri *tr = &s->tris[t];
				if (tr->degen) continue;
				for (c = 0; c < 3; ++c) if (tr->v[c] == corner) break;
				if (c >= 3) continue;
				if (s->cand_ep[t] == s->cand_epoch) continue;
				s->cand_ep[t] = s->cand_epoch;
				s->cand_tri[nc] = t;
				s->cand_pos[nc] = c;
				++nc;
			}
		}
	}
	if (nc == 0) return;

	/* order candidates by triangle index (post-reorder relative order) */
	{
		/* insertion sort by cand_tri */
		int a, b;
		for (a = 1; a < nc; ++a) {
			int kt = s->cand_tri[a], kp = s->cand_pos[a];
			b = a - 1;
			while (b >= 0 && s->cand_tri[b] > kt) {
				s->cand_tri[b + 1] = s->cand_tri[b];
				s->cand_pos[b + 1] = s->cand_pos[b];
				--b;
			}
			s->cand_tri[b + 1] = kt;
			s->cand_pos[b + 1] = kp;
		}
	}

	/* Reset every candidate corner slot to the library's identity default.
	 * The original rebuilds psTspace from that identity for the whole mesh; a
	 * corner that is not reached by any group (e.g. an isolated
	 * GROUP_WITH_ANY triangle) must therefore remain identity rather than keep
	 * a stale value from a previous state.  Groups below overwrite the slots
	 * they actually cover. */
	for (ci = 0; ci < nc; ++ci) {
		int t = s->cand_tri[ci];
		int p = s->cand_pos[ci];
		int face = s->tris[t].org_face;
		int slot = face * 4 + s->tris[t].v[p];
		ed_slot_prepare(s, slot);
	}

	/* new key epoch for assignment / working orientation */
	s->asg_epoch++;
	if (s->asg_epoch == 0) { memset(s->asg_ep, 0, sizeof(int) * (size_t)s->tri_count); s->asg_epoch = 1; }
	s->wo_epoch++;
	if (s->wo_epoch == 0) { memset(s->wo_ep, 0, sizeof(int) * (size_t)s->tri_count); s->wo_epoch = 1; }

	nK = ed_v3(0, 0, 0);

	/* seed and grow groups */
	for (ci = 0; ci < nc; ++ci) {
		int seed = s->cand_tri[ci];
		int seedp = s->cand_pos[ci];
		int orient, head, tail;
		if (s->tris[seed].gwa) continue;
		if (s->asg_ep[seed] == s->asg_epoch) continue;
		orient = ed_wo_get(s, seed);

		s->asg_ep[seed] = s->asg_epoch;
		s->grp_tri[0] = seed; s->grp_pos[0] = seedp; s->grp_n = 1;
		s->que[0] = seed; head = 0; tail = 1;

		while (head < tail) {
			int T = s->que[head++];
			int p = ed_tri_pos_of_wid(s, T, wid);
			int e[2], m;
			if (p < 0) continue;
			e[0] = p;
			e[1] = (p > 0) ? (p - 1) : 2;
			for (m = 0; m < 2; ++m) {
				int U = s->tris[T].nbr[e[m]];
				int pU;
				if (U < 0) continue;
				if (s->tris[U].degen) continue;
				if (s->asg_ep[U] == s->asg_epoch) continue;
				pU = ed_tri_pos_of_wid(s, U, wid);
				if (pU < 0) continue;
				if (s->tris[U].gwa) ed_wo_set(s, U, orient);
				if (ed_wo_get(s, U) != orient) continue;
				s->asg_ep[U] = s->asg_epoch;
				s->grp_tri[s->grp_n] = U;
				s->grp_pos[s->grp_n] = pU;
				++s->grp_n;
				s->que[tail++] = U;
			}
		}

		/* project each member's derivatives onto the shared representative
		 * normal (that of the seed's welded corner) exactly once */
		nK = ed_tri_normal(s, seed, seedp);
		{
			int gi;
			for (gi = 0; gi < s->grp_n; ++gi) {
				int t = s->grp_tri[gi];
				s->proj_os[gi] = mikk_core_project_normalize(s->tris[t].d.vOs, nK);
				s->proj_ot[gi] = mikk_core_project_normalize(s->tris[t].d.vOt, nK);
			}
		}

		/* per-member subgroup selection + evaluation */
		for (si = 0; si < s->grp_n; ++si) {
			int f = s->grp_tri[si];
			EditTri *tf = &s->tris[f];
			int gi;
			s->sub_n = 0;
			if (tf->gwa) {
				for (gi = 0; gi < s->grp_n; ++gi)
					s->sub_tri[s->sub_n++] = s->grp_tri[gi];
			} else {
				for (gi = 0; gi < s->grp_n; ++gi) {
					int t = s->grp_tri[gi];
					if (t == f || s->tris[t].org_face == tf->org_face) {
						s->sub_tri[s->sub_n++] = t;
					} else {
						float cs = ed_vdot(s->proj_os[si], s->proj_os[gi]);
						float ct = ed_vdot(s->proj_ot[si], s->proj_ot[gi]);
						if (cs > s->thres_cos && ct > s->thres_cos)
							s->sub_tri[s->sub_n++] = t;
					}
				}
			}
			/* ascending tri index (EvalTspace iterates the sorted list) */
			qsort(s->sub_tri, (size_t)s->sub_n, sizeof(int), ed_cmp_int);

			{
				MikkEditTangent val = ed_eval_members(s, wid, orient, s->sub_tri, s->sub_n);
				int slot = tf->org_face * 4 + tf->v[s->grp_pos[si]];
				ed_slot_add(s, slot, &val);
				ed_trace_face(s, tf->org_face);
			}
		}
	}
}

/* Phase 2: inherit results for bad (position-degenerate) corners at `wid`. */
static void ed_process_key_bad(MikkEditSession *s, int wid)
{
	int slot;

	if (wid < 0 || (size_t)wid >= (size_t)s->wid_cap) return;

	for (slot = s->wid[wid].slot; slot >= 0; slot = s->slot_next[slot]) {
		int face = slot >> 2;
		int corner = slot & 3;
		int base = s->face_tri0[face];
		int nt = s->face_ntri[face];
		int good_contains = 0;
		int k;

		/* Is this corner contained in any non-degenerate subtriangle? */
		for (k = 0; k < nt; ++k) {
			int t = base + k;
			EditTri *tr = &s->tris[t];
			int c;
			if (tr->degen) continue;
			for (c = 0; c < 3; ++c) if (tr->v[c] == corner) { good_contains = 1; break; }
			if (good_contains) break;
		}
		if (good_contains) continue;
		if (s->slot_wid[slot] != wid) continue;	/* moved by an earlier copy */

		if (nt == 2) {
			EditTri *a = &s->tris[base];
			EditTri *b = &s->tris[base + 1];
			if (a->degen != b->degen) {
				/* QUAD_ONE_DEGEN_TRI: copy from good sibling by position */
				EditTri *g = a->degen ? b : a;
				int c, i;
				MikkCoreVec3 pdst = ed_face_pos(s, face, corner);
				int found = 0;
				for (i = 0; i < 3; ++i) {
					if (ed_veq(ed_face_pos(s, face, g->v[i]), pdst)) {
						int srcslot = face * 4 + g->v[i];
						MikkEditTangent v = ed_slot_current(s, srcslot);
						ed_slot_force(s, slot, &v);
						(void)c;
						found = 1;
						break;
					}
				}
				if (found) continue;
			}
		}

		/* key-based donor: first good triangle carrying `wid` (min tri index) */
		{
			int slot2, best_tri = -1, best_pos = -1;
			for (slot2 = s->wid[wid].slot; slot2 >= 0; slot2 = s->slot_next[slot2]) {
				int f2 = slot2 >> 2;
				int c2 = slot2 & 3;
				int b2 = s->face_tri0[f2];
				int n2 = s->face_ntri[f2];
				int kk, cc;
				for (kk = 0; kk < n2; ++kk) {
					int t = b2 + kk;
					EditTri *tr = &s->tris[t];
					if (tr->degen) continue;
					for (cc = 0; cc < 3; ++cc) if (tr->v[cc] == c2) break;
					if (cc >= 3) continue;
					if (best_tri < 0 || t < best_tri) { best_tri = t; best_pos = cc; }
				}
			}
			if (best_tri >= 0) {
				int srcslot = s->tris[best_tri].org_face * 4 + s->tris[best_tri].v[best_pos];
				MikkEditTangent v = ed_slot_current(s, srcslot);
				ed_slot_force(s, slot, &v);
			} else {
				MikkEditTangent id = ed_identity();
				ed_slot_force(s, slot, &id);
			}
		}
	}
}

/* Refresh the missing corner of a quad with exactly one degenerate subtriangle
 * if any corner of that quad carries welded id `wid`. */
static void ed_process_key_qod_refresh(MikkEditSession *s, int wid)
{
	int slot;
	if (wid < 0 || (size_t)wid >= (size_t)s->wid_cap) return;
	for (slot = s->wid[wid].slot; slot >= 0; slot = s->slot_next[slot]) {
		int face = slot >> 2;
		int base = s->face_tri0[face];
		int nt = s->face_ntri[face];
		EditTri *a, *b, *g;
		int missing = -1, c, i;
		MikkCoreVec3 pdst;
		if (nt != 2) continue;
		a = &s->tris[base];
		b = &s->tris[base + 1];
		if (a->degen == b->degen) continue;
		g = a->degen ? b : a;
		/* missing corner = the one of 0..3 not present in the good sibling */
		for (c = 0; c < 4; ++c) {
			int present = 0;
			for (i = 0; i < 3; ++i) if (g->v[i] == c) { present = 1; break; }
			if (!present) { missing = c; break; }
		}
		if (missing < 0) continue;
		pdst = ed_face_pos(s, face, missing);
		for (i = 0; i < 3; ++i) {
			if (ed_veq(ed_face_pos(s, face, g->v[i]), pdst)) {
				int srcslot = face * 4 + g->v[i];
				int dstslot = face * 4 + missing;
				MikkEditTangent v = ed_slot_current(s, srcslot);
				ed_slot_force(s, dstslot, &v);
				break;
			}
		}
	}
}

/* ------------------------------------------------------------------------- */
/* adjacency build helpers                                                   */

static void ed_build_all_adjacency(MikkEditSession *s)
{
	int cap = s->tri_count ? s->tri_count * 3 : 1;
	int *ea;
	int n = 0, i, t;
	EdEdgeTri *et;
	ea = (int *)ed_alloc(s, (size_t)cap * 2 * sizeof(int));
	et = (EdEdgeTri *)ed_alloc(s, (size_t)(s->tri_count ? s->tri_count : 1) * sizeof(EdEdgeTri));
	if (!ea || !et) { ed_free(s, ea); ed_free(s, et); return; }
	for (t = 0; t < s->tri_count; ++t) {
		EditTri *tr = &s->tris[t];
		int p;
		if (tr->degen) continue;
		for (p = 0; p < 3; ++p) {
			int wa = s->slot_wid[(size_t)tr->org_face * 4 + tr->v[p]];
			int wb = s->slot_wid[(size_t)tr->org_face * 4 + tr->v[(p + 1) % 3]];
			int u = ED_MIN(wa, wb), v = ED_MAX(wa, wb);
			if (u < 0 || v < 0) continue;
			ea[n * 2 + 0] = u;
			ea[n * 2 + 1] = v;
			++n;
		}
	}
	qsort(ea, (size_t)n, 2 * sizeof(int), ed_cmp_intpair);
	for (i = 0; i < n; ++i) {
		if (i > 0 && ea[i * 2] == ea[(i - 1) * 2] && ea[i * 2 + 1] == ea[(i - 1) * 2 + 1])
			continue;
		ed_pair_edge(s, ea[i * 2], ea[i * 2 + 1], et);
	}
	ed_free(s, ea);
	ed_free(s, et);
}

/* ------------------------------------------------------------------------- */
/* validation / creation                                                     */

static int ed_finite3(const float v[3])
{
	return isfinite(v[0]) && isfinite(v[1]) && isfinite(v[2]);
}
static int ed_finite2(const float v[2])
{
	return isfinite(v[0]) && isfinite(v[1]);
}
static int ed_valid_face(const MikkEditFace *f)
{
	int c;
	if (f->count != 3 && f->count != 4) return 0;
	for (c = 0; c < f->count; ++c) {
		float len2;
		if (!ed_finite3(f->position[c])) return 0;
		if (!ed_finite3(f->normal[c])) return 0;
		if (!ed_finite2(f->uv[c])) return 0;
		len2 = f->normal[c][0]*f->normal[c][0] + f->normal[c][1]*f->normal[c][1] + f->normal[c][2]*f->normal[c][2];
		if (len2 <= 0.0f) return 0;
		if (fabsf(sqrtf(len2) - 1.0f) > 1e-5f) return 0;
	}
	return 1;
}

static void *ed_alloc_array(MikkEditSession *s, size_t count, size_t elem)
{
	if (count != 0 && elem > (size_t)-1 / count) return NULL;
	return ed_alloc(s, count * elem);
}

MikkEditSession *mikk_edit_create(int face_count, const MikkEditFace *faces,
                                  float angular_threshold,
                                  const MikkEditAllocator *allocator)
{
	MikkEditSession *s;
	size_t slot_count, tri_count, bucket_cap, i;
	int f;
	int tri_index = 0;
	MikkEditAllocator use_alloc;

	if (face_count <= 0 || faces == NULL) return NULL;
	if (face_count > (int)(INT_MAX >> 2)) return NULL;
	if (!isfinite(angular_threshold) || angular_threshold < 0.0f || angular_threshold > 180.0f) return NULL;
	if (allocator && (!allocator->allocate || !allocator->release)) return NULL;
	for (f = 0; f < face_count; ++f) if (!ed_valid_face(&faces[f])) return NULL;

	slot_count = (size_t)face_count * 4u;
	tri_count = 0;
	for (f = 0; f < face_count; ++f) tri_count += (size_t)(faces[f].count == 4 ? 2 : 1);
	if (tri_count > (size_t)INT_MAX) return NULL;

	if (allocator) use_alloc = *allocator;
	else { use_alloc.userdata = NULL; use_alloc.allocate = NULL; use_alloc.release = NULL; }

	/* Every edit-path allocation, including this session object, goes through
	 * the caller's allocator (or the C library when none was supplied). */
	if (use_alloc.allocate) s = (MikkEditSession *)use_alloc.allocate(use_alloc.userdata, sizeof(MikkEditSession));
	else s = (MikkEditSession *)malloc(sizeof(MikkEditSession));
	if (!s) return NULL;
	memset(s, 0, sizeof(*s));
	s->alloc = use_alloc;

	s->face_count = face_count;
	s->tri_count = (int)tri_count;
	s->slot_count = (int)slot_count;
	s->thres_cos = (float)cos((angular_threshold * (float)M_PI) / 180.0f);
	/* At most slot_count welded ids are live at once, but an update creates a
	 * replacement id before releasing the old one for a changed corner, so
	 * allow transient slack of another slot_count. */
	if (slot_count > ((size_t)INT_MAX / 2u) - 4u) { mikk_edit_free(s); return NULL; }
	s->wid_cap = (int)(slot_count * 2u + 4u);

	bucket_cap = 16;
	while (bucket_cap < (size_t)s->wid_cap * 2u + 1u) {
		if (bucket_cap > ((size_t)-1) / 2u) { mikk_edit_free(s); return NULL; }
		bucket_cap *= 2u;
	}
	s->bucket_cap = bucket_cap;

	/* allocations */
	s->faces = (MikkEditFace *)ed_alloc_array(s, slot_count / 4u, sizeof(MikkEditFace));
	s->face_tri0 = (int *)ed_alloc_array(s, (size_t)face_count, sizeof(int));
	s->face_ntri = (int *)ed_alloc_array(s, (size_t)face_count, sizeof(int));
	s->tris = (EditTri *)ed_alloc_array(s, tri_count ? tri_count : 1, sizeof(EditTri));
	s->out = (MikkEditTangent *)ed_alloc_array(s, slot_count, sizeof(MikkEditTangent));

	s->wid_key = (float *)ed_alloc_array(s, (size_t)s->wid_cap * 8u, sizeof(float));
	s->wid = (EditWidEntry *)ed_alloc_array(s, (size_t)s->wid_cap, sizeof(EditWidEntry));
	s->wid_free = (int *)ed_alloc_array(s, (size_t)s->wid_cap, sizeof(int));
	s->bucket = (int *)ed_alloc_array(s, s->bucket_cap, sizeof(int));

	s->slot_wid = (int *)ed_alloc_array(s, slot_count, sizeof(int));
	s->slot_next = (int *)ed_alloc_array(s, slot_count, sizeof(int));
	s->slot_prev = (int *)ed_alloc_array(s, slot_count, sizeof(int));

	s->cand_tri = (int *)ed_alloc_array(s, tri_count ? tri_count : 1, sizeof(int));
	s->cand_pos = (int *)ed_alloc_array(s, tri_count ? tri_count : 1, sizeof(int));
	s->cand_ep = (int *)ed_alloc_array(s, tri_count ? tri_count : 1, sizeof(int));
	s->asg_ep = (int *)ed_alloc_array(s, tri_count ? tri_count : 1, sizeof(int));
	s->wo_orient = (int *)ed_alloc_array(s, tri_count ? tri_count : 1, sizeof(int));
	s->wo_ep = (int *)ed_alloc_array(s, tri_count ? tri_count : 1, sizeof(int));
	s->grp_tri = (int *)ed_alloc_array(s, tri_count ? tri_count : 1, sizeof(int));
	s->grp_pos = (int *)ed_alloc_array(s, tri_count ? tri_count : 1, sizeof(int));
	s->sub_tri = (int *)ed_alloc_array(s, tri_count ? tri_count : 1, sizeof(int));
	s->proj_os = (MikkCoreVec3 *)ed_alloc_array(s, tri_count ? tri_count : 1, sizeof(MikkCoreVec3));
	s->proj_ot = (MikkCoreVec3 *)ed_alloc_array(s, tri_count ? tri_count : 1, sizeof(MikkCoreVec3));
	s->que = (int *)ed_alloc_array(s, tri_count ? tri_count : 1, sizeof(int));

	s->slot_ep = (int *)ed_alloc_array(s, slot_count, sizeof(int));
	s->slot_cnt = (int *)ed_alloc_array(s, slot_count, sizeof(int));
	s->shadow = (MikkEditTangent *)ed_alloc_array(s, slot_count, sizeof(MikkEditTangent));
	s->touched = (int *)ed_alloc_array(s, slot_count, sizeof(int));

	s->eval_ep = (int *)ed_alloc_array(s, (size_t)face_count, sizeof(int));
	s->eval_list = (int *)ed_alloc_array(s, (size_t)face_count, sizeof(int));
	s->pub_ep = (int *)ed_alloc_array(s, (size_t)face_count, sizeof(int));
	s->pub_list = (int *)ed_alloc_array(s, (size_t)face_count, sizeof(int));
	s->face_mark = (int *)ed_alloc_array(s, (size_t)face_count, sizeof(int));
	s->face_last = (int *)ed_alloc_array(s, (size_t)face_count, sizeof(int));
	s->uniq = (int *)ed_alloc_array(s, (size_t)face_count, sizeof(int));
	s->changed = (int *)ed_alloc_array(s, (size_t)face_count, sizeof(int));

	s->stat_eval = (int *)ed_alloc_array(s, (size_t)face_count, sizeof(int));
	s->stat_pub = (int *)ed_alloc_array(s, (size_t)face_count, sizeof(int));

	if (!s->faces || !s->face_tri0 || !s->face_ntri || !s->tris || !s->out ||
	    !s->wid_key || !s->wid || !s->wid_free || !s->bucket ||
	    !s->slot_wid || !s->slot_next || !s->slot_prev ||
	    !s->cand_tri || !s->cand_pos || !s->cand_ep || !s->asg_ep ||
	    !s->wo_orient || !s->wo_ep || !s->grp_tri || !s->grp_pos || !s->sub_tri ||
	    !s->proj_os || !s->proj_ot || !s->que ||
	    !s->slot_ep || !s->slot_cnt || !s->shadow || !s->touched ||
	    !s->eval_ep || !s->eval_list || !s->pub_ep || !s->pub_list ||
	    !s->face_mark || !s->face_last || !s->uniq || !s->changed ||
	    !s->stat_eval || !s->stat_pub)
	{
		mikk_edit_free(s);
		return NULL;
	}

	/* init tables */
	for (i = 0; i < s->bucket_cap; ++i) s->bucket[i] = -1;
	for (i = 0; i < (size_t)s->wid_cap; ++i) { s->wid[i].slot = -1; s->wid[i].next = -1; }
	for (i = 0; i < slot_count; ++i) { s->slot_wid[i] = -1; s->slot_next[i] = -1; s->slot_prev[i] = -1; }
	for (i = 0; i < (size_t)tri_count; ++i) {
		s->tris[i].nbr[0] = s->tris[i].nbr[1] = s->tris[i].nbr[2] = -1;
	}
	/* Epoch/mark scratch is allocated uninitialised; clear it so the first
	 * epoch comparison treats every entry as fresh. */
	memset(s->cand_ep, 0, sizeof(int) * (size_t)(tri_count ? tri_count : 1));
	memset(s->asg_ep, 0, sizeof(int) * (size_t)(tri_count ? tri_count : 1));
	memset(s->wo_ep, 0, sizeof(int) * (size_t)(tri_count ? tri_count : 1));
	memset(s->wo_orient, 0, sizeof(int) * (size_t)(tri_count ? tri_count : 1));
	memset(s->slot_ep, 0, sizeof(int) * slot_count);
	memset(s->slot_cnt, 0, sizeof(int) * slot_count);
	memset(s->eval_ep, 0, sizeof(int) * (size_t)face_count);
	memset(s->pub_ep, 0, sizeof(int) * (size_t)face_count);
	memset(s->face_mark, 0, sizeof(int) * (size_t)face_count);
	memset(s->face_last, 0, sizeof(int) * (size_t)face_count);
	for (f = 0; f < face_count; ++f) {
		s->face_tri0[f] = tri_index;
		s->face_ntri[f] = (faces[f].count == 4) ? 2 : 1;
		tri_index += s->face_ntri[f];
	}
	for (f = 0; f < face_count; ++f) s->faces[f] = faces[f];

	/* The original initialises every tangent-space slot to a fixed identity
	 * (vOs=(1,0,0), magS=1, vOt=(0,1,0), magT=1, orient=false) and only
	 * overwrites those that a group actually writes.  Isolated GROUP_WITH_ANY
	 * corners keep this identity, so seed the committed results the same way. */
	for (i = 0; i < slot_count; ++i) s->out[i] = ed_identity();

	/* subtriangle corner sets + derivative state */
	for (f = 0; f < face_count; ++f)
		ed_recompute_face_state(s, f);

	/* welded ids for every used corner */
	for (f = 0; f < face_count; ++f) {
		int count = s->faces[f].count;
		int c;
		for (c = 0; c < count; ++c) {
			float key[8];
			int wid;
			int slot = f * 4 + c;
			ed_make_key(&s->faces[f], c, key);
			wid = ed_wid_get_or_create(s, key);
			if (wid < 0) { mikk_edit_free(s); return NULL; }
			ed_inc_add(s, wid, slot);
		}
	}

	/* adjacency */
	ed_build_all_adjacency(s);

	/* full initial evaluation (allowed only at creation) */
	s->slot_epoch = 1;
	s->touched_n = 0;
	s->eval_epoch = 1;
	s->eval_n = 0;
	{
		int w;
		for (w = 0; w < s->wid_serial; ++w) {
			if (s->wid[w].slot < 0) continue;
			ed_process_key_good(s, w);
		}
		for (w = 0; w < s->wid_serial; ++w) {
			if (s->wid[w].slot < 0) continue;
			ed_process_key_qod_refresh(s, w);
			ed_process_key_bad(s, w);
		}
	}
	/* commit */
	for (i = 0; i < (size_t)s->touched_n; ++i) {
		int slot = s->touched[i];
		s->out[slot] = s->shadow[slot];
	}

	/* creation statistics: all faces evaluated and published */
	for (f = 0; f < face_count; ++f) { s->stat_eval[f] = f; s->stat_pub[f] = f; }
	s->stats.evaluated_count = (size_t)face_count;
	s->stats.published_count = (size_t)face_count;
	s->stats.evaluated_faces = s->stat_eval;
	s->stats.published_faces = s->stat_pub;

	return s;
}

/* ------------------------------------------------------------------------- */
/* update                                                                     */

static int ed_face_value_equal(const MikkEditFace *a, const MikkEditFace *b)
{
	int c;
	if (a->count != b->count) return 0;
	for (c = 0; c < a->count; ++c) {
		int k;
		for (k = 0; k < 3; ++k) if (!(a->position[c][k] == b->position[c][k])) return 0;
		for (k = 0; k < 3; ++k) if (!(a->normal[c][k] == b->normal[c][k])) return 0;
		for (k = 0; k < 2; ++k) if (!(a->uv[c][k] == b->uv[c][k])) return 0;
	}
	return 1;
}

static void ed_clear_stats(MikkEditSession *s)
{
	s->stats.evaluated_count = 0;
	s->stats.published_count = 0;
	s->stats.evaluated_faces = s->stat_eval;
	s->stats.published_faces = s->stat_pub;
}

int mikk_edit_update(MikkEditSession *s, const MikkEditUpdate *updates, size_t count)
{
	size_t i;
	int nuniq = 0, nchanged = 0;
	int *akeys = NULL;
	int *edges = NULL;
	int *snap = NULL;
	int akeys_n = 0, edges_n = 0;
	EdEdgeTri *etmp = NULL;

	if (!s) return 0;
	if (count == 0) { ed_clear_stats(s); return 1; }
	if (!updates) return 0;

	/* validate every entry (even ones later overwritten) */
	s->face_mark_epoch++;
	if (s->face_mark_epoch == 0) { memset(s->face_mark, 0, sizeof(int) * (size_t)s->face_count); s->face_mark_epoch = 1; }
	for (i = 0; i < count; ++i) {
		const MikkEditUpdate *u = &updates[i];
		if (u->face < 0 || u->face >= s->face_count) return 0;
		if (!ed_valid_face(&u->value)) return 0;
		if (u->value.count != s->faces[u->face].count) return 0;
		if (s->face_mark[u->face] != s->face_mark_epoch) {
			s->face_mark[u->face] = s->face_mark_epoch;
			s->uniq[nuniq++] = u->face;
		}
		s->face_last[u->face] = (int)i;	/* last wins */
	}
	for (i = 0; i < (size_t)nuniq; ++i) {
		int f = s->uniq[i];
		if (!ed_face_value_equal(&updates[s->face_last[f]].value, &s->faces[f]))
			s->changed[nchanged++] = f;
	}
	if (nchanged == 0) { ed_clear_stats(s); return 1; }

	/* per-update working allocations (all happen before any mutation).
	 * akeys: at most 2 welded ids per changed corner (8 per face).
	 * edges: at most 6 edges per subtriangle for old+new (<= 24 per face).
	 * snap: copy of the affected welded ids for the phase-2 pass. */
	akeys = (int *)ed_alloc(s, (size_t)nchanged * 16u * sizeof(int));
	edges = (int *)ed_alloc(s, (size_t)nchanged * 32u * sizeof(int));
	etmp = (EdEdgeTri *)ed_alloc(s, ((size_t)s->tri_count ? (size_t)s->tri_count : 1) * sizeof(EdEdgeTri));
	snap = (int *)ed_alloc(s, (size_t)nchanged * 16u * sizeof(int));
	if (!akeys || !edges || !etmp || !snap) {
		ed_free(s, akeys); ed_free(s, edges); ed_free(s, etmp); ed_free(s, snap);
		return 0;
	}

	/* ---- snapshot old edges of changed faces ---- */
	for (i = 0; i < (size_t)nchanged; ++i) {
		int f = s->changed[i];
		int base = s->face_tri0[f];
		int nt = s->face_ntri[f];
		int k, p;
		for (k = 0; k < nt; ++k) {
			EditTri *tr = &s->tris[base + k];
			if (tr->degen) continue;
			for (p = 0; p < 3; ++p) {
				int wa = s->slot_wid[(size_t)f * 4 + tr->v[p]];
				int wb = s->slot_wid[(size_t)f * 4 + tr->v[(p + 1) % 3]];
				int u = ED_MIN(wa, wb), v = ED_MAX(wa, wb);
				if (u < 0 || v < 0) continue;
				if ((edges_n + 1) * 2 <= (int)((size_t)nchanged * 24u)) {
					edges[edges_n * 2] = u;
					edges[edges_n * 2 + 1] = v;
					++edges_n;
				}
			}
		}
	}

	/* ---- apply face records and recompute state + welding ---- */
	for (i = 0; i < (size_t)nchanged; ++i) {
		int f = s->changed[i];
		int count;
		int c;
		s->faces[f] = updates[s->face_last[f]].value;
		ed_recompute_face_state(s, f);	/* traces InitTriInfo entry */
		count = s->faces[f].count;
		for (c = 0; c < count; ++c) {
			int slot = f * 4 + c;
			int oldwid = s->slot_wid[slot];
			float key[8];
			int newwid;
			ed_make_key(&s->faces[f], c, key);
			newwid = ed_wid_get_or_create(s, key);
			if (newwid < 0) {
				/* Unreachable: wid_cap reserves slot_count spare ids, and a
				 * single update creates at most slot_count. */
				ed_free(s, akeys); ed_free(s, edges); ed_free(s, etmp); ed_free(s, snap);
				return 0;
			}
			if (oldwid >= 0) { akeys[akeys_n++] = oldwid; }
			if (newwid != oldwid) {
				if (oldwid >= 0) {
					ed_inc_remove(s, slot);
					if (s->wid[oldwid].slot < 0) ed_wid_destroy(s, oldwid);
				}
				ed_inc_add(s, newwid, slot);
			}
			akeys[akeys_n++] = newwid;
		}
	}

	/* ---- snapshot new edges of changed faces ---- */
	for (i = 0; i < (size_t)nchanged; ++i) {
		int f = s->changed[i];
		int base = s->face_tri0[f];
		int nt = s->face_ntri[f];
		int k, p;
		for (k = 0; k < nt; ++k) {
			EditTri *tr = &s->tris[base + k];
			if (tr->degen) continue;
			for (p = 0; p < 3; ++p) {
				int wa = s->slot_wid[(size_t)f * 4 + tr->v[p]];
				int wb = s->slot_wid[(size_t)f * 4 + tr->v[(p + 1) % 3]];
				int u = ED_MIN(wa, wb), v = ED_MAX(wa, wb);
				if (u < 0 || v < 0) continue;
				if ((edges_n + 1) * 2 <= (int)((size_t)nchanged * 24u)) {
					edges[edges_n * 2] = u;
					edges[edges_n * 2 + 1] = v;
					++edges_n;
				}
			}
		}
	}

	/* ---- re-pair affected edges ---- */
	for (i = 0; i < (size_t)edges_n; ++i)
		ed_pair_edge(s, edges[i * 2], edges[i * 2 + 1], etmp);

	/* ---- dedup affected welded ids ---- */
	qsort(akeys, (size_t)akeys_n, sizeof(int), ed_cmp_int);
	{
		int w, m = 0;
		for (w = 0; w < akeys_n; ++w)
			if (m == 0 || akeys[m - 1] != akeys[w]) akeys[m++] = akeys[w];
		akeys_n = m;
	}

	/* ---- new evaluation epoch ---- */
	s->slot_epoch++;
	if (s->slot_epoch == 0) { memset(s->slot_ep, 0, sizeof(int) * (size_t)s->slot_count); s->slot_epoch = 1; }
	s->touched_n = 0;
	s->eval_epoch++;
	if (s->eval_epoch == 0) { memset(s->eval_ep, 0, sizeof(int) * (size_t)s->face_count); s->eval_epoch = 1; }
	s->eval_n = 0;

	/* ---- Phase 1: good group evaluation at every affected welded id ---- */
	for (i = 0; i < (size_t)akeys_n; ++i)
		ed_process_key_good(s, akeys[i]);

	/* ---- Phase 2: inheritance for bad corners (operate on a snapshot of the
	 * affected ids so incidence relinking performed by the copies is safe) ---- */
	{
		int snapn = 0, si;
		for (i = 0; i < (size_t)akeys_n; ++i) snap[snapn++] = akeys[i];
		for (si = 0; si < snapn; ++si) {
			ed_process_key_qod_refresh(s, snap[si]);
			ed_process_key_bad(s, snap[si]);
		}
	}

	/* ---- commit touched slots + collect published faces ---- */
	s->pub_epoch++;
	if (s->pub_epoch == 0) { memset(s->pub_ep, 0, sizeof(int) * (size_t)s->face_count); s->pub_epoch = 1; }
	{
		int pn = 0;
		for (i = 0; i < (size_t)s->touched_n; ++i) {
			int slot = s->touched[i];
			int f = slot >> 2;
			s->out[slot] = s->shadow[slot];
			if (s->pub_ep[f] != s->pub_epoch) {
				s->pub_ep[f] = s->pub_epoch;
				s->pub_list[pn++] = f;
			}
		}
		qsort(s->pub_list, (size_t)pn, sizeof(int), ed_cmp_int);
		s->stats.published_count = (size_t)pn;
		s->stats.published_faces = s->stat_pub;
		for (i = 0; i < (size_t)pn; ++i) s->stat_pub[i] = s->pub_list[i];
	}
	/* evaluated faces (dedup of traced entries); eval_list already unique */
	{
		int en = s->eval_n;
		qsort(s->eval_list, (size_t)en, sizeof(int), ed_cmp_int);
		s->stats.evaluated_count = (size_t)en;
		s->stats.evaluated_faces = s->stat_eval;
		for (i = 0; i < (size_t)en; ++i) s->stat_eval[i] = s->eval_list[i];
	}

	ed_free(s, akeys);
	ed_free(s, edges);
	ed_free(s, etmp);
	ed_free(s, snap);
	return 1;
}

/* ------------------------------------------------------------------------- */
/* accessors                                                                  */

int mikk_edit_get(const MikkEditSession *s, int face, int corner, MikkEditTangent *out)
{
	if (!s || !out) return 0;
	if (face < 0 || face >= s->face_count) return 0;
	if (corner < 0 || corner >= s->faces[face].count) return 0;
	*out = s->out[(size_t)face * 4 + corner];
	return 1;
}

const MikkEditStats *mikk_edit_last_update(const MikkEditSession *s)
{
	if (!s) return NULL;
	return &s->stats;
}

void mikk_edit_free(MikkEditSession *s)
{
	if (!s) return;
	ed_free(s, s->faces);
	ed_free(s, s->face_tri0);
	ed_free(s, s->face_ntri);
	ed_free(s, s->tris);
	ed_free(s, s->out);
	ed_free(s, s->wid_key);
	ed_free(s, s->wid);
	ed_free(s, s->wid_free);
	ed_free(s, s->bucket);
	ed_free(s, s->slot_wid);
	ed_free(s, s->slot_next);
	ed_free(s, s->slot_prev);
	ed_free(s, s->cand_tri);
	ed_free(s, s->cand_pos);
	ed_free(s, s->cand_ep);
	ed_free(s, s->asg_ep);
	ed_free(s, s->wo_orient);
	ed_free(s, s->wo_ep);
	ed_free(s, s->grp_tri);
	ed_free(s, s->grp_pos);
	ed_free(s, s->sub_tri);
	ed_free(s, s->proj_os);
	ed_free(s, s->proj_ot);
	ed_free(s, s->que);
	ed_free(s, s->slot_ep);
	ed_free(s, s->slot_cnt);
	ed_free(s, s->shadow);
	ed_free(s, s->touched);
	ed_free(s, s->eval_ep);
	ed_free(s, s->eval_list);
	ed_free(s, s->pub_ep);
	ed_free(s, s->pub_list);
	ed_free(s, s->face_mark);
	ed_free(s, s->face_last);
	ed_free(s, s->uniq);
	ed_free(s, s->changed);
	ed_free(s, s->stat_eval);
	ed_free(s, s->stat_pub);
	/* the session struct itself follows the same allocator */
	if (s->alloc.release) s->alloc.release(s->alloc.userdata, s);
	else free(s);
}
