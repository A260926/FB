/**
 *  examples/edit.c
 *
 *  Builds a small mesh with a mirror seam, creates an editable tangent-space
 *  session, performs one UV edit, and writes every original face corner's full
 *  tangent record (tangent, real bitangent, both magnitudes, orientation) to the
 *  text file given as argv[1].  Also prints the actual evaluated and published
 *  face lists of the update.
 *
 *  Usage: edit <output.txt>
 */

#include "mikktspace_edit.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

/* A 4x2 grid of quads that is mirrored across x==0: the right half uses
 * increasing U, the left half uses decreasing U.  The seam faces touch in
 * position but differ in UV, so they weld only where attributes coincide. */
static int build_mesh(MikkEditFace *faces)
{
	int n = 0;
	int y, x;
	for (y = 0; y < 2; ++y) {
		for (x = -2; x < 2; ++x) {
			MikkEditFace *f = &faces[n++];
			float x0 = (float)x, x1 = (float)(x + 1);
			float y0 = (float)y, y1 = (float)(y + 1);
			float ua, ub;
			int k;
			memset(f, 0, sizeof(*f));
			f->count = 4;
			f->position[0][0] = x0; f->position[0][1] = y0;
			f->position[1][0] = x1; f->position[1][1] = y0;
			f->position[2][0] = x1; f->position[2][1] = y1;
			f->position[3][0] = x0; f->position[3][1] = y1;
			/* mirror seam: left half maps U in reverse */
			if (x < 0) { ua = -(float)(x + 1) * 0.25f; ub = -(float)x * 0.25f; }
			else       { ua = (float)x * 0.25f;       ub = (float)(x + 1) * 0.25f; }
			f->uv[0][0] = ua; f->uv[0][1] = (float)y * 0.5f;
			f->uv[1][0] = ub; f->uv[1][1] = (float)y * 0.5f;
			f->uv[2][0] = ub; f->uv[2][1] = (float)(y + 1) * 0.5f;
			f->uv[3][0] = ua; f->uv[3][1] = (float)(y + 1) * 0.5f;
			for (k = 0; k < 4; ++k) {
				f->normal[k][0] = 0.0f;
				f->normal[k][1] = 0.0f;
				f->normal[k][2] = 1.0f;
			}
		}
	}
	return n;
}

int main(int argc, char **argv)
{
	MikkEditFace faces[8];
	MikkEditSession *session;
	MikkEditUpdate update;
	MikkEditTangent tangent;
	const MikkEditStats *stats;
	FILE *out;
	int face_count;
	int i, c;

	if (argc != 2) {
		fprintf(stderr, "usage: %s <output.txt>\n", argv[0]);
		return 2;
	}

	face_count = build_mesh(faces);
	session = mikk_edit_create(face_count, faces, 180.0f, NULL);
	if (!session) {
		fprintf(stderr, "mikk_edit_create failed\n");
		return 1;
	}

	/* Edit one corner's U coordinate of the face straddling the seam. */
	{
		int target = 1;
		memset(&update, 0, sizeof(update));
		update.face = target;
		update.value = faces[target];
		update.value.uv[0][0] += 1.0f / 64.0f;
		if (!mikk_edit_update(session, &update, 1)) {
			fprintf(stderr, "mikk_edit_update failed\n");
			mikk_edit_free(session);
			return 1;
		}
	}

	stats = mikk_edit_last_update(session);

	out = fopen(argv[1], "w");
	if (!out) {
		fprintf(stderr, "cannot open %s\n", argv[1]);
		mikk_edit_free(session);
		return 1;
	}
	fprintf(out, "# face corner tx ty tz bx by bz mag_s mag_t orientation\n");
	for (i = 0; i < face_count; ++i) {
		int corners = faces[i].count;
		for (c = 0; c < corners; ++c) {
			if (!mikk_edit_get(session, i, c, &tangent)) {
				fprintf(stderr, "mikk_edit_get(%d,%d) failed\n", i, c);
				fclose(out);
				mikk_edit_free(session);
				return 1;
			}
			fprintf(out, "%d %d %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %d\n",
			        i, c,
			        tangent.tangent[0], tangent.tangent[1], tangent.tangent[2],
			        tangent.bitangent[0], tangent.bitangent[1], tangent.bitangent[2],
			        tangent.mag_s, tangent.mag_t, tangent.orientation);
		}
	}
	fclose(out);

	printf("evaluated:");
	for (i = 0; i < (int)stats->evaluated_count; ++i)
		printf(" %d", stats->evaluated_faces[i]);
	printf("\npublished:");
	for (i = 0; i < (int)stats->published_count; ++i)
		printf(" %d", stats->published_faces[i]);
	printf("\n");

	mikk_edit_free(session);
	return 0;
}
