/** @file
 *
 * B-Spline intersection queries.
 *
 * This module implements the intersection of two non-rational, clamped
 * B-Splines of degree one to three. Both splines must have the same
 * dimensionality, either two or three. The result consists of up to three
 * kinds of data:
 *
 * - isolated intersection points (::tsIntersectionPoint),
 * - maximal algebraically coincident parameter intervals
 *   (::tsIntersectionOverlap), and
 * - parameter boxes that could not be resolved within the given budget
 *   (::tsIntersectionPending).
 *
 * All parameters refer to the original knot domains of the input splines. In
 * particular, parameters are never reported in the local (Bezier) [0, 1]
 * coordinate system of a decomposing segment.
 *
 * The implementation is conservative: it reports a complete result
 * (tsIntersectionResult#complete == 1) only if every pair of original knot
 * intervals has either been excluded by a bounding-box argument or is covered
 * by one of the returned entities. Otherwise, the remaining parameter boxes
 * are returned in tsIntersectionResult#pending and a reason is stored in
 * tsIntersectionResult#reason.
 */

#ifndef TINYSPLINE_INTERSECT_H
#define TINYSPLINE_INTERSECT_H

#include "tinyspline.h"

#ifdef __cplusplus
extern "C" {
#endif



/*! @name Intersection Result
 *
 * @{
 */
/**
 * An isolated intersection point.
 *
 * The parameter interval [\p u0_min, \p u0_max] is a small interval around the
 * intersection on the original parameter axis of the first spline. It never
 * exceeds the parameter tolerance passed to ::ts_bspline_intersect. The
 * parameter interval [\p u1_min, \p u1_max] plays the same role for the second
 * spline. Both intervals are ordered ascending.
 *
 * \p u0 and \p u1 are a pair of representative parameters. They lie within the
 * corresponding intervals (up to floating point rounding). Evaluating both
 * splines at \p u0 and \p u1 results in points whose distance does not exceed
 * the spatial tolerance.
 *
 * \p position is the evaluated intersection position (taken from the first
 * spline). For two-dimensional splines, the third component is set to zero.
 *
 * \p span0 and \p span1 identify the original non-zero knot intervals that
 * produced this intersection. They are the indices of the left knots of the
 * intervals, i.e., span0 is a knot index k with
 * knots[k] < knots[k + 1] and u0 in [knots[k], knots[k + 1]]. Reports that
 * would be possible on both sides of a continuous interior knot are assigned
 * to the interval on the right. The rightmost domain endpoint belongs to the
 * last interval. At a knot of full multiplicity (a real break), the left and
 * right hand sides keep their own interval identity and are not connected.
 */
typedef struct
{
	/** Index of the left knot of the first original interval. */
	size_t span0;

	/** Index of the left knot of the second original interval. */
	size_t span1;

	/** Lower bound of the parameter interval on the first spline. */
	tsReal u0_min;

	/** Upper bound of the parameter interval on the first spline. */
	tsReal u0_max;

	/** Lower bound of the parameter interval on the second spline. */
	tsReal u1_min;

	/** Upper bound of the parameter interval on the second spline. */
	tsReal u1_max;

	/** Representative parameter on the first spline. */
	tsReal u0;

	/** Representative parameter on the second spline. */
	tsReal u1;

	/** Intersection position. The third component is zero for 2D splines. */
	tsReal position[3];
} tsIntersectionPoint;

/**
 * A maximal algebraically coincident parameter segment.
 *
 * An overlap is described on a pair of original knot intervals (identified by
 * \p span0 and \p span1). Within these intervals the two splines are
 * algebraically identical after an affine reparametrization:
 *
 *     u1 = a * u0 + b
 *
 * The coefficient \p a may be negative, which means that the two splines
 * traverse the coincident segment in opposite directions.
 *
 * [\p u0_min, \p u0_max] is the maximal corresponding parameter segment, with
 * \p u0_min <= \p u0_max. The second spline parameters at the two segment
 * endpoints are stored in \p u1_at_u0_min and \p u1_at_u0_max. This makes the
 * traversal direction explicit even if \p a is negative; the two values are
 * not sorted.
 *
 * Overlaps from different original interval pairs are kept as separate
 * records.
 */
typedef struct
{
	/** Index of the left knot of the first original interval. */
	size_t span0;

	/** Index of the left knot of the second original interval. */
	size_t span1;

	/** Lower bound of the corresponding segment on the first spline. */
	tsReal u0_min;

	/** Upper bound of the corresponding segment on the first spline. */
	tsReal u0_max;

	/** Second spline parameter at \p u0_min. */
	tsReal u1_at_u0_min;

	/** Second spline parameter at \p u0_max. */
	tsReal u1_at_u0_max;

	/** Slope of the affine parameter correspondence (u1 = a * u0 + b). */
	tsReal a;

	/** Intercept of the affine parameter correspondence. */
	tsReal b;
} tsIntersectionOverlap;

/**
 * A parameter box that could not be excluded or resolved.
 *
 * A pending box covers a part of the original parameter domains of both
 * splines that may still contain an intersection. Pending boxes are only
 * returned if the result is not complete.
 */
typedef struct
{
	/** Index of the left knot of the first original interval. */
	size_t span0;

	/** Index of the left knot of the second original interval. */
	size_t span1;

	/** Lower bound of the parameter box on the first spline. */
	tsReal u0_min;

	/** Upper bound of the parameter box on the first spline. */
	tsReal u0_max;

	/** Lower bound of the parameter box on the second spline. */
	tsReal u1_min;

	/** Upper bound of the parameter box on the second spline. */
	tsReal u1_max;
} tsIntersectionPending;

/**
 * The result of ::ts_bspline_intersect.
 *
 * All arrays are owned by the result and are never aliases of the input
 * splines. Use ::ts_intersection_result_init to create an empty result,
 * ::ts_intersection_result_copy to deep copy a result, and
 * ::ts_intersection_result_free to release it. A result object may be reused
 * for several queries; a successful (or incomplete) query replaces the
 * previous content as a whole.
 *
 * \p complete is one if and only if every parameter box has been excluded or
 * is represented by one of the arrays above. If \p complete is zero, the
 * query has not proved the absence of further intersections; the arrays must
 * not be interpreted as a complete (possibly empty) answer.
 */
typedef struct
{
	/** Isolated intersection points. */
	tsIntersectionPoint *points;

	/** Number of isolated intersection points. */
	size_t num_points;

	/** Coincident parameter segments. */
	tsIntersectionOverlap *overlaps;

	/** Number of coincident parameter segments. */
	size_t num_overlaps;

	/** Unresolved parameter boxes. */
	tsIntersectionPending *pending;

	/** Number of unresolved parameter boxes. */
	size_t num_pending;

	/** Non-zero if the result is complete. */
	int complete;

	/**
	 * Number of parameter boxes actually expanded by the query.  A box is
	 * one pair of original knot intervals (the unit of work charged
	 * against the box budget).
	 */
	size_t num_boxes;

	/** Human readable reason if \p complete is zero. Empty otherwise. */
	char reason[100];
} tsIntersectionResult;

/**
 * Creates an empty intersection result.
 */
TINYSPLINE_API tsIntersectionResult
ts_intersection_result_init(void);

/**
 * Creates a deep copy of \p src and stores the result in \p dest. \p src and
 * \p dest may be the same instance.
 *
 * @return TS_SUCCESS
 * 	On success.
 * @return TS_MALLOC
 * 	If allocating memory failed.
 */
TINYSPLINE_API tsError
ts_intersection_result_copy(const tsIntersectionResult *src,
                            tsIntersectionResult *dest,
                            tsStatus *status);

/**
 * Moves the content of \p src to \p dest. \p src is left empty. The previous
 * content of \p dest is not released.
 */
TINYSPLINE_API void
ts_intersection_result_move(tsIntersectionResult *src,
                            tsIntersectionResult *dest);

/**
 * Releases the content of \p result and resets it to an empty result.
 */
TINYSPLINE_API void
ts_intersection_result_free(tsIntersectionResult *result);
/*! @} */



/*! @name Intersection Query
 *
 * @{
 */
/**
 * Computes the intersection of \p spline0 and \p spline1.
 *
 * Supported inputs are non-rational, clamped B-Splines of degree one to three.
 * Both splines must have the same dimensionality (two or three). Control point
 * and knot coordinates must be finite and their absolute values must not
 * exceed 100. Every non-zero knot interval must be at least 1e-4 wide.
 *
 * \p spatial_tolerance is the maximum distance between the two evaluated
 * positions of an isolated intersection (1e-8 <= tolerance <= 1e-4).
 * \p param_tolerance0 and \p param_tolerance1 are the maximum widths of the
 * reported parameter intervals on the respective original parameter axes
 * (1e-8 <= tolerance <= 1e-4).
 *
 * \p box_budget is the maximum number of parameter boxes the query may expand.
 * It must be positive. If the budget is exhausted, \p result contains pending
 * boxes covering the unresolved parameter regions and complete is zero.
 *
 * On error the previous content of \p result is left untouched. On success
 * (including an incomplete result), the previous content of \p result is
 * released and replaced as a whole.
 *
 * @param[in] spline0
 * 	The first spline.
 * @param[in] spline1
 * 	The second spline.
 * @param[in] spatial_tolerance
 * 	The spatial tolerance.
 * @param[in] param_tolerance0
 * 	The parameter tolerance on the original parameter axis of \p spline0.
 * @param[in] param_tolerance1
 * 	The parameter tolerance on the original parameter axis of \p spline1.
 * @param[in] box_budget
 * 	The maximum number of parameter boxes to expand.
 * @param[out] result
 * 	The output result.
 * @param[out] status
 * 	The status of this function. May be NULL.
 * @return TS_SUCCESS
 * 	On success.
 * @return TS_MALLOC
 * 	If allocating memory failed.
 * @return TS_NO_RESULT
 * 	If the input is not supported.
 */
TINYSPLINE_API tsError
ts_bspline_intersect(const tsBSpline *spline0,
                     const tsBSpline *spline1,
                     tsReal spatial_tolerance,
                     tsReal param_tolerance0,
                     tsReal param_tolerance1,
                     size_t box_budget,
                     tsIntersectionResult *result,
                     tsStatus *status);
/*! @} */



#ifdef __cplusplus
}
#endif

#endif /* TINYSPLINE_INTERSECT_H */
