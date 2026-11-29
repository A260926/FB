/** @file
 *
 * Double-spline intersection query for TinySpline.
 *
 * Given two non-rational clamped B-spline curves @c a and @c b (both of
 * dimension 2 or 3, degree 1 to 3, double precision), ::ts_bspline_intersect
 * finds:
 *
 * - isolated intersection points (including tangencies and fold-backs),
 * - parametrically coincident curve segments (polynomial identity under an
 *   affine reparametrization), and
 * - unresolved parameter boxes that may still contain solutions when the
 *   working box budget is exhausted or floating point precision is
 *   insufficient to separate two candidates.
 *
 * All parameter values are reported on the original knot domains of the
 * input splines (never on the local [0, 1] domain of an internal Bezier
 * segment). The result object owns all of its data: it never references the
 * knots or control points of the input splines.
 */

#ifndef TINYSPLINE_INTERSECT_H
#define TINYSPLINE_INTERSECT_H

#include "tinyspline.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * A single, isolated intersection point.
 *
 * The same spatial location reached by two different parameter pairs is
 * reported as two distinct entries; de-duplication only happens with respect
 * to the parameter pair. Reports on a shared knot are assigned to the
 * original (non-zero) knot interval to the right of the knot; the rightmost
 * domain endpoint belongs to the last interval.
 */
typedef struct
{
	/** Parameter interval of the first spline, [u_first, u_last]. */
	tsReal u_first, u_last;

	/** Parameter interval of the second spline, [v_first, v_last]. */
	tsReal v_first, v_last;

	/** Representative parameter of the first spline inside its interval. */
	tsReal u;

	/** Representative parameter of the second spline inside its interval. */
	tsReal v;

	/** Intersection location, always three components. For two dimensional
	 * splines the third component is 0. */
	tsReal point[3];

	/**
	 * Lower index of the original non-zero knot interval of the first
	 * spline: u lies in [knots[interval_a], knots[interval_a + 1]].
	 */
	size_t interval_a;

	/** Lower index of the original non-zero knot interval of the second
	 * spline. */
	size_t interval_b;
} tsIntersection;

/**
 * A coincident curve segment.
 *
 * On the reported intervals the two curve restrictions are the same
 * polynomial arc, related by the affine reparametrization
 *
 *     v = alpha * u + beta
 *
 * where @c alpha may be negative. The endpoint directions are written out
 * explicitly so the orientation can be read off without inspecting
 * @c alpha.
 */
typedef struct
{
	/** First endpoint of the segment on the first spline's axis. */
	tsReal u_first;

	/** Second endpoint of the segment on the first spline's axis. */
	tsReal u_last;

	/** Parameter of the second spline at @c u_first (v = alpha*u+beta). */
	tsReal v_at_u_first;

	/** Parameter of the second spline at @c u_last. */
	tsReal v_at_u_last;

	/** Slope of the affine correspondence v = alpha*u+beta. */
	tsReal alpha;

	/** Offset of the affine correspondence v = alpha*u+beta. */
	tsReal beta;

	/** Spatial location at (u_first, v_at_u_first), three components. */
	tsReal point_first[3];

	/** Spatial location at (u_last, v_at_u_last), three components. */
	tsReal point_last[3];

	/** Lower index of the original knot interval of the first spline. */
	size_t interval_a;

	/** Lower index of the original knot interval of the second spline. */
	size_t interval_b;
} tsCoincidence;

/**
 * An unresolved parameter box.
 *
 * The axis-aligned box [u_first, u_last] x [v_first, v_last] could neither
 * be excluded as solution-free nor fully classified. Any solution that has
 * not been reported elsewhere lies inside one of these boxes.
 */
typedef struct
{
	/** Bounds on the first spline's parameter axis. */
	tsReal u_first, u_last;

	/** Bounds on the second spline's parameter axis. */
	tsReal v_first, v_last;

	/** Lower index of the original knot interval of the first spline. */
	size_t interval_a;

	/** Lower index of the original knot interval of the second spline. */
	size_t interval_b;
} tsPendingBox;

/**
 * The result of ::ts_bspline_intersect.
 *
 * Create with ::ts_intersections_init, release with
 * ::ts_intersections_free, deep copy with ::ts_intersections_copy. The
 * structure owns every array it contains; the input splines can be freed
 * immediately after the query returns.
 *
 * A query that returns ::TS_SUCCESS is complete if, and only if,
 * @c complete is non-zero. An incomplete result is a regular, valid result:
 * @c pending contains the boxes that cover all remaining possible
 * solutions. It must not be treated as an empty intersection.
 */
typedef struct
{
	/** Isolated intersection points. */
	tsIntersection *isolated;

	/** Number of isolated intersection points. */
	size_t num_isolated;

	/** Coincident curve segments. */
	tsCoincidence *overlaps;

	/** Number of coincident curve segments. */
	size_t num_overlaps;

	/** Unresolved parameter boxes. */
	tsPendingBox *pending;

	/** Number of unresolved parameter boxes. */
	size_t num_pending;

	/** Non-zero if the whole parameter domain has been classified. */
	int complete;

	/** Number of working boxes actually expanded during the search. */
	size_t boxes_expanded;

	/**
	 * Machine readable reason why @c complete is zero. Zero means the
	 * query completed. See ::tsIntersectionIncompleteReason.
	 */
	int reason;
} tsIntersections;

/**
 * Reasons for an incomplete (but still valid) intersection result.
 */
typedef enum
{
	/** The whole parameter domain was classified. */
	TS_INTERSECTION_COMPLETE = 0,

	/** The working box budget was exhausted. */
	TS_INTERSECTION_BUDGET_EXHAUSTED = 1,

	/** Floating point precision could not separate two candidates. */
	TS_INTERSECTION_PRECISION_LIMIT = 2
} tsIntersectionIncompleteReason;

/**
 * Initializes an empty result object. The resulting object can be passed to
 * ::ts_bspline_intersect and ::ts_intersections_free.
 *
 * @return
 * 	An empty result object.
 */
tsIntersections TINYSPLINE_API
ts_intersections_init(void);

/**
 * Creates a deep copy of @p src and stores it in @p dest. The copy does not
 * share any memory with @p src.
 *
 * @param[in] src
 * 	The result to copy.
 * @param[out] dest
 * 	Receives the copy. Should be initialized with ::ts_intersections_init
 * 	(any pre-existing data is released first).
 * @param[out] status
 * 	The status of this function. May be NULL.
 * @return TS_SUCCESS
 * 	On success.
 * @return TS_MALLOC
 * 	If allocating memory failed.
 */
tsError TINYSPLINE_API
ts_intersections_copy(const tsIntersections *src,
                      tsIntersections *dest,
                      tsStatus *status);

/**
 * Releases the data of @p result. After this call the object is empty again
 * and can be reused or passed to ::ts_intersections_free once more.
 *
 * @param[in,out] result
 * 	The result to release.
 */
void TINYSPLINE_API
ts_intersections_free(tsIntersections *result);

/**
 * Intersects two B-spline curves.
 *
 * Both splines must be non-rational, clamped, of degree 1 to 3, and both
 * must have dimension 2 or 3 with matching dimensionality. All control
 * points must be finite. Constant splines are rejected. Spatial and
 * parameter tolerances must lie in [1e-8, 1e-4]. The budget must be a
 * positive integer.
 *
 * On error, @p result is left untouched. On success (complete or not) the
 * previous contents of @p result are replaced atomically; the result owns
 * all of its data and never references the input splines.
 *
 * @param[in] a
 * 	First curve.
 * @param[in] b
 * 	Second curve.
 * @param[in] spatial_tolerance
 * 	Maximum distance between two back-substituted locations that are
 * 	reported as an intersection. Range: [1e-8, 1e-4].
 * @param[in] param_tolerance_a
 * 	Maximum width of an isolated point's parameter interval on @p a's
 * 	axis. Range: [1e-8, 1e-4].
 * @param[in] param_tolerance_b
 * 	Same as @p param_tolerance_a for @p b's axis.
 * @param[in] box_budget
 * 	Maximum number of working boxes that may be expanded. Positive.
 * @param[out] result
 * 	Receives the intersections, coincidences, pending boxes and status
 * 	flags. Must be initialized with ::ts_intersections_init.
 * @param[out] status
 * 	The status of this function. May be NULL.
 * @return TS_SUCCESS
 * 	On success, including incomplete results (inspect
 * 	tsIntersections#complete).
 * @return TS_DIM_ZERO
 * 	If a spline has dimension 0.
 * @return TS_DEG_GE_NCTRLP
 * 	If a spline has degree 0 (constant splines are not supported).
 * @return TS_NO_RESULT
 * 	If the splines or tolerances do not satisfy the documented
 * 	preconditions.
 * @return TS_MALLOC
 * 	If allocating memory failed.
 */
tsError TINYSPLINE_API
ts_bspline_intersect(const tsBSpline *a,
                     const tsBSpline *b,
                     tsReal spatial_tolerance,
                     tsReal param_tolerance_a,
                     tsReal param_tolerance_b,
                     size_t box_budget,
                     tsIntersections *result,
                     tsStatus *status);

#ifdef __cplusplus
}
#endif

#endif /* TINYSPLINE_INTERSECT_H */
