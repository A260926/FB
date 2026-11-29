/**
 *  mikktspace_edit.h
 *
 *  Incremental, editable tangent-space session.
 *
 *  The session owns a copy of all face records and of every emitted corner
 *  tangent.  A successful update replaces whole face records and re-evaluates
 *  only the local closure affected by the change, using the same welding,
 *  grouping, tangent evaluation and degenerate-inheritance rules as the
 *  original offline entry point (genTangSpace).
 *
 *  This file is an addition to the original MikkTSpace distribution.  The
 *  original mikktspace.h/.c remain source and ABI compatible.
 */

#ifndef __MIKKTSPACE_EDIT_H__
#define __MIKKTSPACE_EDIT_H__

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* One face record.  Only the first `count` corners are used.  `count` is 3 or
 * 4.  position/normal/uv are copied by the session; normal must be unit length
 *  within 1e-5. */
typedef struct {
	int count;
	float position[4][3];
	float normal[4][3];
	float uv[4][2];
} MikkEditFace;

/* Full tangent-space result for one face corner: real bitangent (not a sign
 * substitute), both true magnitudes and the orientation flag of m_setTSpace. */
typedef struct {
	float tangent[3];
	float bitangent[3];
	float mag_s;
	float mag_t;
	int orientation;
} MikkEditTangent;

/* One replacement of a whole face record.  `face` is the original 0-based face
 * number. */
typedef struct {
	int face;
	MikkEditFace value;
} MikkEditUpdate;

/* Result of the most recent successful update.  `evaluated_faces` lists the
 * original face numbers that actually entered the triangle-attribute
 * (InitTriInfo) or tangent-generation (GenerateTSpaces) stage.  `published_
 * faces` lists the original face numbers whose corner results were committed.
 * Both are sorted, de-duplicated and remain valid until the next successful
 * update or free. */
typedef struct {
	size_t evaluated_count;
	size_t published_count;
	const int *evaluated_faces;
	const int *published_faces;
} MikkEditStats;

/* Allocation hooks.  When `allocate` is NULL the session uses the C library
 * allocator.  When non-NULL both callbacks must be non-NULL and every session
 * allocation/release goes through them. */
typedef struct {
	void *userdata;
	void *(*allocate)(void *userdata, size_t size);
	void (*release)(void *userdata, void *ptr);
} MikkEditAllocator;

typedef struct MikkEditSession MikkEditSession;

/* Create a session from face_count face records.  Returns NULL on invalid
 * input or allocation failure.  The input array is not referenced afterwards. */
MikkEditSession *mikk_edit_create(int face_count, const MikkEditFace *faces,
                                  float angular_threshold,
                                  const MikkEditAllocator *allocator);

/* Apply a batch of whole-face replacements.  Face numbers and corner counts are
 * immutable; duplicate face numbers within the batch take the last entry.  A
 * batch with no effective change succeeds without evaluation.  On any failure
 * (invalid entry or allocation failure) every snapshot, corner result and
 * statistic keeps its previous value and a later valid update still works.
 * Returns 1 on success, 0 on failure. */
int mikk_edit_update(MikkEditSession *session, const MikkEditUpdate *updates,
                     size_t count);

/* Copy the full tangent record of one face corner.  Returns 0 (and leaves the
 * output untouched) for an invalid face/corner. */
int mikk_edit_get(const MikkEditSession *session, int face, int corner,
                  MikkEditTangent *out);

/* Statistics of the most recent successful update (or of creation). */
const MikkEditStats *mikk_edit_last_update(const MikkEditSession *session);

/* Destroy a session.  free(NULL) is a no-op. */
void mikk_edit_free(MikkEditSession *session);

#ifdef __cplusplus
}
#endif

#endif
