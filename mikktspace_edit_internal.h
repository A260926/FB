/**
 *  mikktspace_edit_internal.h
 *
 *  Shared production-stage helpers used by both the original offline entry
 *  point (genTangSpace) and the incremental edit session (mikktspace_edit.c).
 *
 *  These functions are implemented in mikktspace.c.  They expose the exact
 *  arithmetic stages of the original implementation (triangle derivatives,
 *  quad diagonal selection, texture area, normal projection, per-corner
 *  tangent-space contribution and quad averaging) so that the edit path does
 *  not re-derive an approximating tangent algorithm.
 */

#ifndef __MIKKTSPACE_EDIT_INTERNAL_H__
#define __MIKKTSPACE_EDIT_INTERNAL_H__

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct MikkCoreVec3 {
	float x, y, z;
} MikkCoreVec3;

typedef struct MikkCoreTriInfo {
	MikkCoreVec3 vOs, vOt;
	float mag_s, mag_t;
	int orient_preserving;	/* 1 iff signed texture area is > 0 */
	int group_with_any;		/* 1 iff the triangle is not "good" (zero uv area or zero magnitude) */
} MikkCoreTriInfo;

/* InitTriInfo()'s per-triangle derivative stage.
 * pos[0..2] are the triangle positions in corner order, uv[0..2] the texture
 * coordinates.  Values match the fields written by InitTriInfo exactly. */
void mikk_core_tri_info(const MikkCoreVec3 pos[3], const float uv[3][2], MikkCoreTriInfo *out);

/* GenerateInitialVerticesIndexList()'s quad diagonal rule.
 * Returns 1 when diagonal 0-2 is chosen, 0 when diagonal 1-3 is chosen.
 * (UV diagonal length first, positions only to break an exact tie.) */
int mikk_core_quad_diag_02(const MikkCoreVec3 pos[4], const float uv[4][2]);

/* CalcTexArea() (twice the signed texture area, returned as absolute value). */
float mikk_core_tex_area(const float uv[3][2]);

/* Project a vector onto the plane perpendicular to a unit normal and normalize. */
MikkCoreVec3 mikk_core_project_normalize(MikkCoreVec3 v, MikkCoreVec3 n);

typedef struct MikkCoreContrib {
	MikkCoreVec3 vOs, vOt;
	float mag_s, mag_t;
	float angle;
} MikkCoreContrib;

/* One contribution of EvalTspace(): n is the representative-corner normal,
 * p_prev/p_rep/p_next are the triangle positions around the representative
 * corner in the original piTriList order (i0, i1, i2).  Returns 1. */
int mikk_core_eval_contrib(const MikkCoreTriInfo *tri, MikkCoreVec3 n,
                           MikkCoreVec3 p_prev, MikkCoreVec3 p_rep, MikkCoreVec3 p_next,
                           MikkCoreContrib *out);

/* AvgTSpace(): average two tangent-space samples (second sample passed by value). */
void mikk_core_avg_tspace(float *mag_s, MikkCoreVec3 *os, float *mag_t, MikkCoreVec3 *ot,
                          float mag_s2, MikkCoreVec3 os2, float mag_t2, MikkCoreVec3 ot2);

#ifdef __cplusplus
}
#endif

#endif
