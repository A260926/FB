//
// Copyright (c) 1993-2026 Robert McNeel & Associates. All rights reserved.
// OpenNURBS, Rhinoceros, and Rhino3D are registered trademarks of Robert
// McNeel & Associates.
//
// THIS SOFTWARE IS PROVIDED "AS IS" WITHOUT EXPRESS OR IMPLIED WARRANTY.
// ALL IMPLIED WARRANTIES OF FITNESS FOR ANY PARTICULAR PURPOSE AND OF
// MERCHANTABILITY ARE HEREBY DISCLAIMED.
//
// For complete openNURBS copyright information see <http://www.opennurbs.org>.
//
////////////////////////////////////////////////////////////////

#if !defined(OPENNURBS_BREP_ISOSPLIT_INC_)
#define OPENNURBS_BREP_ISOSPLIT_INC_

#include "opennurbs.h"

/*
Description:
  ON_IsoSplitMap reports how the elements of the source brep are
  represented in the result brep returned by ON_SplitBrepFaceIso().

Remarks:
  - face_images and edge_images are indexed by the source brep
    face and edge indices.  Every entry is a complete, duplicate free
    list of valid result brep indices.
  - edge_images is ordered by the source edge's increasing normalized
    curve parameter, so the first image covers the start of the source
    edge and the last image covers its end.
  - cut_edges lists, in result brep edge index order, only the edges
    that were newly created along the cutting isoparametric curve.
*/
class ON_CLASS ON_IsoSplitMap
{
public:
  ON_IsoSplitMap() = default;
  ~ON_IsoSplitMap() = default;
  ON_IsoSplitMap(const ON_IsoSplitMap&) = default;
  ON_IsoSplitMap& operator=(const ON_IsoSplitMap&) = default;

  // face_images[source_face_index] lists every result face that
  // carries material originating from that source face.
  std::vector<std::vector<int>> face_images;

  // edge_images[source_edge_index] lists the result edges that
  // partition the source edge, ordered by increasing normalized
  // parameter of the source edge.
  std::vector<std::vector<int>> edge_images;

  // Result brep edge indices of the new edges that lie on the
  // cutting isoparametric curve.  Each is shared by exactly two
  // trims belonging to two different result faces.
  std::vector<int> cut_edges;
};

/*
Description:
  Splits one face of a brep along an isoparametric curve so that the
  connected material regions on either side of the cut become separate
  faces, which can be assigned independent rendering materials.

  The result is a complete new brep.  The source brep is never modified.
  Holes are preserved (they are never filled), a single side of the cut
  may produce several faces when the cut crosses holes or a concave
  outer boundary, and every original shared edge is partitioned by one
  ordered split table that is applied to every trim using that edge,
  including trims on faces other than the split face.

Parameters:
  source - [in] Valid, compact, oriented manifold brep with no singular
    edges and no periodic seams.  The split face's underlying surface
    must be an ON_NurbsSurface with degrees 1..3 in both directions,
    strictly positive weights and clamped knot vectors.
  face - [in] Index of the face in source.m_F[] to split.
  dir - [in] 0 splits at fixed u (the new edge runs in the v direction),
    1 splits at fixed v (the new edge runs in the u direction).
  parameter - [in] Finite value strictly inside the split face surface's
    domain in direction dir.  Domain endpoints are rejected.
  result - [in/out] Receives the new brep.  Must not alias source.
    On failure its prior content is preserved.
  map - [in/out] Receives the source to result element mapping.
    On failure its prior content is preserved.
  log - [in] Optional log for failure descriptions.

Returns:
  true if successful.  false when the input is unsupported or invalid,
  in which case result, map and source are left unchanged.

Supported input geometry:
  Every 2d trimming curve involved, including the trims of every edge
  split by the cut, is a 2d ON_LineCurve whose boundary lies inside the
  face's valid parameter rectangle.  The 3d edge curves may be rational
  curves referenced through restricted or reversed ON_CurveProxy
  objects; the proxy's curve domain is never assumed to equal the edge
  domain.  Other faces and loop shapes are not restricted beyond the
  global brep requirements.
*/
ON_DECL
bool ON_SplitBrepFaceIso(
  const ON_Brep& source,
  int face,
  int dir,
  double parameter,
  ON_Brep& result,
  ON_IsoSplitMap& map,
  ON_TextLog* log = nullptr
  );

#endif
