
#pragma once

#include "Shape.h"

#define MSDFGEN_EDGE_LENGTH_PRECISION 4

namespace msdfgen {

/** Assigns colors to edges of the shape in accordance to the multi-channel distance field technique.
 *  May split some edges if necessary.
 *  angleThreshold specifies the maximum angle (in radians) to be considered a corner, for example 3 (~172 degrees).
 *  Values below 1/2 PI will be treated as the external angle.
 */
void edgeColoringSimple(Shape &shape, double angleThreshold, unsigned long long seed = 0);

/**
 * Applies the same simple coloring rules as edgeColoringSimple, but uses the
 * explicitly supplied corner indices instead of detecting them from the
 * shape. cornerIndices[c] is the sorted list of joint indices of contour c
 * (a joint index is the index of the edge that starts at the joint, matching
 * the convention used by edgeColoringSimple). The vector must contain one
 * entry per shape.contours entry (empty for contourless/empty contours).
 *
 * This entry point lets a reusable coloring plan feed a single, unified set
 * of corners (e.g. the union of corners over a whole morph interval) into the
 * standard no-corner / single-corner / multi-corner handling.
 */
void edgeColoringSimpleWithCorners(Shape &shape, const std::vector<std::vector<int> > &cornerIndices, unsigned long long seed = 0);

/** The alternative "ink trap" coloring strategy is designed for better results with typefaces
 *  that use ink traps as a design feature. It guarantees that even if all edges that are shorter than
 *  both their neighboring edges are removed, the coloring remains consistent with the established rules.
 */
void edgeColoringInkTrap(Shape &shape, double angleThreshold, unsigned long long seed = 0);

/** The alternative coloring by distance tries to use different colors for edges that are close together.
 *  This should theoretically be the best strategy on average. However, since it needs to compute the distance
 *  between all pairs of edges, and perform a graph optimization task, it is much slower than the rest.
 */
void edgeColoringByDistance(Shape &shape, double angleThreshold, unsigned long long seed = 0);

}
