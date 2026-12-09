use std::{cmp::Ordering, ops::ControlFlow};

use geo_types::{Coord, Line, MultiPolygon};
use sif_itree::ITree;

use crate::algorithm::kernels::Kernel;
use crate::coordinate_position::CoordPos;
use crate::intersects::value_in_between;
use crate::{GeoNum, LinesIter, Orientation};

/// A Y-coordinate wrapper that implements `Ord` for use in the interval tree.
/// Unlike a full point comparison, this only compares Y values, avoiding
/// unnecessary X comparisons since we know X is always zero in our usage.
#[derive(PartialEq, Clone, Copy)]
struct YValue<T: GeoNum>(T);

impl<T: GeoNum> std::fmt::Debug for YValue<T> {
    fn fmt(&self, f: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
        f.debug_tuple("Y").field(&self.0).finish()
    }
}

impl<T: GeoNum> PartialOrd for YValue<T> {
    fn partial_cmp(&self, other: &Self) -> Option<Ordering> {
        Some(self.cmp(other))
    }
}

/// Direct Y-value comparison, no X coordinate overhead
impl<T: GeoNum> Ord for YValue<T> {
    fn cmp(&self, other: &Self) -> Ordering {
        self.0.total_cmp(&other.0)
    }
}

impl<T: GeoNum> Eq for YValue<T> {}

impl<T: GeoNum> From<T> for YValue<T> {
    fn from(y: T) -> Self {
        YValue(y)
    }
}

struct YIntervalSegment<T: GeoNum> {
    segment: (Coord<T>, Coord<T>),
    /// Pre-computed maximum x-coordinate of the segment endpoints.
    /// Used for early rejection of segments that don't extend far enough right.
    /// This avoids computing max(seg.0.x, seg.1.x) for every point query.
    x_max: T,
    /// Index of the ring this segment belongs to (see [`IntervalTreeMultiPolygon::rings`]).
    ring_id: u32,
}

/// The rings of one [`geo_types::Polygon`], referenced by their index in the tree segments'
/// `ring_id`.
#[derive(Debug)]
struct PolygonRings {
    exterior: u32,
    holes: Vec<u32>,
}

/// Per-ring accumulator for a point query.
#[derive(Clone, Copy, Default)]
struct RingAcc {
    /// Signed winding contribution of the ring's segments for the query point.
    winding: i32,
    /// The query point lies on one of the ring's segments.
    on_boundary: bool,
}

/// Number of ring accumulators kept on the stack before falling back to a heap `Vec`.
const STACK_RING_ACC: usize = 16;

/// A [`MultiPolygon`] backed by an [interval tree] for fast point-in-polygon containment queries.
///
/// Use this when you need to test many points against the same fixed (Multi)Polygon — for example,
/// classifying a large point cloud against administrative boundaries, or repeatedly probing a
/// single complex polygon. The index is built once from a [`MultiPolygon`] and amortises its
/// construction cost across subsequent queries; for one-off checks, the plain
/// [`Contains`](crate::Contains) implementation on `MultiPolygon` is preferable.
///
/// Internally, every line segment from each ring (exterior and interior) of every polygon is stored
/// in an interval tree keyed by its y-extent, together with its precomputed maximum x and the id
/// of its ring. A point query visits only those segments whose y-interval covers the query point's
/// y, applies an x-based early rejection, and runs the same robust winding-number test used by
/// [`crate::coordinate_position::coord_pos_relative_to_ring`] — but accumulates the winding
/// separately per ring. The per-ring results are then combined with the exact Polygon semantics
/// (exterior must contain the point; any containing hole makes the point outside; a hit on any ring
/// is a boundary hit) and MultiPolygon semantics (the point is inside if it is inside any
/// component). This keeps the answer identical to the plain `MultiPolygon` predicates regardless of
/// ring orientation, of same-winding hole rings, or of nested/disjoint components such as
/// lake islands and exclaves.
///
/// Queries are exposed via the [`Contains`](crate::Contains) and
/// [`Intersects`](crate::Intersects) traits for both [`Coord`] and [`Point`](crate::Point), and
/// follow the same semantics as their `MultiPolygon` counterparts: `contains` is true only for
/// points strictly in the interior, whereas `intersects` is also true for points on the boundary.
///
/// # Example
///
/// ```
/// use geo::indexed::IntervalTreeMultiPolygon;
/// use geo::{Contains, Intersects, MultiPolygon, Point, wkt};
///
/// // A square with a square hole.
/// let mp: MultiPolygon = wkt!(
///     MULTIPOLYGON(((0.0 0.0, 4.0 0.0, 4.0 4.0, 0.0 4.0, 0.0 0.0),
///                   (1.0 1.0, 1.0 3.0, 3.0 3.0, 3.0 1.0, 1.0 1.0)))
/// );
///
/// // Build the index once, then reuse it across many queries.
/// let indexed = IntervalTreeMultiPolygon::new(&mp);
///
/// assert!(indexed.contains(&Point::new(0.5, 0.5))); // inside the shell
/// assert!(!indexed.contains(&Point::new(2.0, 2.0))); // inside the hole
/// assert!(!indexed.contains(&Point::new(5.0, 5.0))); // outside
///
/// // Unlike `contains`, `intersects` includes the boundary.
/// assert!(indexed.intersects(&Point::new(0.0, 2.0))); // on the shell
/// assert!(indexed.intersects(&Point::new(1.0, 2.0))); // on the hole's edge
/// assert!(!indexed.contains(&Point::new(0.0, 2.0)));
/// ```
///
/// [interval tree]: https://en.wikipedia.org/wiki/Interval_tree
pub struct IntervalTreeMultiPolygon<T: GeoNum> {
    y_interval_tree: ITree<YValue<T>, YIntervalSegment<T>>,
    /// Total number of rings (exterior and holes of every polygon); ring ids in the tree segments
    /// index the per-query accumulators.
    ring_count: usize,
    /// Per-polygon ring structure, in source order.
    polygons: Vec<PolygonRings>,
}

impl<T: GeoNum> IntervalTreeMultiPolygon<T> {
    pub fn new(mp: &MultiPolygon<T>) -> Self {
        let mut items: Vec<sif_itree::Item<YValue<T>, YIntervalSegment<T>>> = Vec::new();
        let mut ring_count = 0usize;
        let mut polygons: Vec<PolygonRings> = Vec::with_capacity(mp.0.len());

        for polygon in &mp.0 {
            let exterior_id = ring_count as u32;
            ring_count += 1;
            let mut polygon_rings = PolygonRings {
                exterior: exterior_id,
                holes: Vec::new(),
            };

            for line in polygon.exterior().lines_iter() {
                items.push(Self::create_segment(line, exterior_id));
            }

            for interior in polygon.interiors() {
                let hole_id = ring_count as u32;
                ring_count += 1;
                polygon_rings.holes.push(hole_id);
                for line in interior.lines_iter() {
                    items.push(Self::create_segment(line, hole_id));
                }
            }

            polygons.push(polygon_rings);
        }

        Self {
            y_interval_tree: ITree::new(items),
            ring_count,
            polygons,
        }
    }

    fn create_segment(
        line: Line<T>,
        ring_id: u32,
    ) -> sif_itree::Item<YValue<T>, YIntervalSegment<T>> {
        let p1 = line.start;
        let p2 = line.end;

        let (y_min_val, y_max_val) = if p1.y.total_cmp(&p2.y).is_le() {
            (p1.y, p2.y)
        } else {
            (p2.y, p1.y)
        };
        let y_min = YValue::from(y_min_val);
        let y_max = YValue::from(y_max_val);

        // Pre-compute maximum x for early rejection during queries
        let x_max = if p1.x.total_cmp(&p2.x).is_ge() {
            p1.x
        } else {
            p2.x
        };

        (
            y_min..y_max,
            YIntervalSegment {
                segment: (p1, p2),
                x_max,
                ring_id,
            },
        )
    }

    /// Locate a coordinate relative to the indexed [`MultiPolygon`], using the same semantics as
    /// [`crate::coordinate_position::CoordinatePosition`] for [`MultiPolygon`] (and hence the
    /// plain `Contains`/`Intersects` predicates).
    pub(crate) fn containment(&self, coord: Coord<T>) -> CoordPos {
        // Per-ring winding accumulators. Most administrative districts have only a handful of
        // rings, so keep the common case allocation-free with a stack array.
        let ring_count = self.ring_count;
        let mut stack_acc = [RingAcc::default(); STACK_RING_ACC];
        let mut heap_acc: Vec<RingAcc>;
        let acc: &mut [RingAcc] = if ring_count <= STACK_RING_ACC {
            &mut stack_acc[..ring_count]
        } else {
            heap_acc = vec![RingAcc::default(); ring_count];
            &mut heap_acc[..]
        };

        // Query for segments whose Y-interval contains point.y. The handler never breaks early:
        // every ring's winding must be accumulated before the Polygon semantics are applied.
        let point_y = YValue::from(coord.y);

        let _ = self
            .y_interval_tree
            .query(point_y..=point_y, |(_, segment)| -> ControlFlow<()> {
                // Early rejection: segment must extend to the right of point.
                if segment.x_max < coord.x {
                    return ControlFlow::Continue(());
                }

                let seg = segment.segment;
                let ring_acc = &mut acc[segment.ring_id as usize];

                // Winding number contribution for this segment, mirroring
                // `coord_pos_relative_to_ring` exactly (same endpoint rules and robust predicates).
                if seg.0.y <= coord.y {
                    if seg.1.y >= coord.y {
                        let o = <T>::Ker::orient2d(seg.0, seg.1, coord);
                        if o == Orientation::CounterClockwise && seg.1.y != coord.y {
                            ring_acc.winding += 1;
                        } else if o == Orientation::Collinear
                            && value_in_between(coord.x, seg.0.x, seg.1.x)
                        {
                            // Point on this ring's boundary.
                            ring_acc.on_boundary = true;
                        }
                    }
                } else if seg.1.y <= coord.y {
                    let o = <T>::Ker::orient2d(seg.0, seg.1, coord);
                    if o == Orientation::Clockwise {
                        ring_acc.winding -= 1;
                    } else if o == Orientation::Collinear
                        && value_in_between(coord.x, seg.0.x, seg.1.x)
                    {
                        // Point on this ring's boundary.
                        ring_acc.on_boundary = true;
                    }
                }

                ControlFlow::Continue(())
            });

        // Combine per-ring results with Polygon / MultiPolygon semantics.
        // Across components, `contains` is true if any component is strictly inside and
        // `intersects` is true if any component is inside or on its boundary, so the aggregate
        // precedence is Inside > OnBoundary > Outside.
        let mut result = CoordPos::Outside;
        for polygon in &self.polygons {
            let exterior = acc[polygon.exterior as usize];
            if exterior.on_boundary {
                result = CoordPos::OnBoundary;
                continue;
            }
            if exterior.winding == 0 {
                // The point is outside the exterior shell of this polygon.
                continue;
            }

            let mut polygon_position = CoordPos::Inside;
            for &hole_id in &polygon.holes {
                let hole = acc[hole_id as usize];
                if hole.on_boundary {
                    polygon_position = CoordPos::OnBoundary;
                    break;
                }
                if hole.winding != 0 {
                    // The point falls inside a hole (lake, etc.): outside the polygon.
                    polygon_position = CoordPos::Outside;
                    break;
                }
            }

            result = combine_positions(result, polygon_position);
            if result == CoordPos::Inside {
                break;
            }
        }

        result
    }
}

/// Aggregate two component positions with Inside taking precedence over OnBoundary.
fn combine_positions(acc: CoordPos, next: CoordPos) -> CoordPos {
    match (acc, next) {
        (CoordPos::Inside, _) | (_, CoordPos::Inside) => CoordPos::Inside,
        (CoordPos::OnBoundary, _) | (_, CoordPos::OnBoundary) => CoordPos::OnBoundary,
        _ => CoordPos::Outside,
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::{Contains, Intersects, point, wkt};

    fn assert_matches_plain(mp: &MultiPolygon<f64>, coords: &[Coord<f64>]) {
        let index = IntervalTreeMultiPolygon::new(mp);
        for coord in coords {
            let p = point! { x: coord.x, y: coord.y };
            let plain_contains = mp.contains(&p);
            let index_contains = index.contains(&p);
            let plain_intersects = mp.intersects(&p);
            let index_intersects = index.intersects(&p);
            assert_eq!(
                index_contains, plain_contains,
                "contains mismatch at {coord:?}"
            );
            assert_eq!(
                index_intersects, plain_intersects,
                "intersects mismatch at {coord:?}"
            );
        }
    }

    #[test]
    fn same_orientation_shell_and_holes_are_handled() {
        // Shell CCW, and the holes are ALSO CCW (non-OGC winding, as in the task data).
        // A single global winding sum would cancel the hole contributions incorrectly.
        let mp: MultiPolygon<f64> = wkt!(
            MULTIPOLYGON((
                (0.0 0.0, 100.0 0.0, 100.0 100.0, 0.0 100.0, 0.0 0.0),
                (40.0 40.0, 40.0 60.0, 60.0 60.0, 60.0 40.0, 40.0 40.0)
            ))
        );
        let index = IntervalTreeMultiPolygon::new(&mp);

        // Solid area between shell and hole.
        assert!(index.contains(&point!(x: 10.0, y: 50.0)));
        // Inside the same-oriented hole: must be outside.
        assert!(!index.contains(&point!(x: 50.0, y: 50.0)));
        assert!(!index.intersects(&point!(x: 50.0, y: 50.0)));
        // On the hole edge.
        assert!(index.intersects(&point!(x: 40.0, y: 50.0)));
        assert!(!index.contains(&point!(x: 40.0, y: 50.0)));
        // On a hole vertex.
        assert!(index.intersects(&point!(x: 40.0, y: 40.0)));
        assert!(!index.contains(&point!(x: 40.0, y: 40.0)));
        // Shell boundary and vertex.
        assert!(index.intersects(&point!(x: 0.0, y: 50.0)));
        assert!(index.intersects(&point!(x: 100.0, y: 100.0)));
        assert!(!index.contains(&point!(x: 100.0, y: 100.0)));
        // Outside.
        assert!(!index.intersects(&point!(x: 200.0, y: 50.0)));
    }

    #[test]
    fn island_in_lake_and_exclave() {
        // Main polygon: CW shell with a CCW lake hole. The island in the lake is a separate
        // polygon component; the exclave is a third component far away.
        let mp: MultiPolygon<f64> = wkt!(
            MULTIPOLYGON(
                ((0.0 0.0, 0.0 100.0, 100.0 100.0, 100.0 0.0, 0.0 0.0),
                 (30.0 30.0, 30.0 70.0, 70.0 70.0, 70.0 30.0, 30.0 30.0)),
                ((45.0 45.0, 45.0 55.0, 55.0 55.0, 55.0 45.0, 45.0 45.0)),
                ((200.0 200.0, 200.0 230.0, 230.0 230.0, 230.0 200.0, 200.0 200.0))
            )
        );
        let index = IntervalTreeMultiPolygon::new(&mp);

        // Land between shell and lake.
        assert!(index.contains(&point!(x: 10.0, y: 50.0)));
        // Lake water (inside the hole, outside the island).
        assert!(!index.contains(&point!(x: 35.0, y: 50.0)));
        assert!(!index.intersects(&point!(x: 35.0, y: 50.0)));
        // The island itself is part of the district.
        assert!(index.contains(&point!(x: 50.0, y: 50.0)));
        // Island boundary.
        assert!(index.intersects(&point!(x: 45.0, y: 50.0)));
        assert!(!index.contains(&point!(x: 45.0, y: 50.0)));
        // Exclave interior and boundary.
        assert!(index.contains(&point!(x: 215.0, y: 215.0)));
        assert!(index.intersects(&point!(x: 200.0, y: 215.0)));
        assert!(!index.contains(&point!(x: 200.0, y: 215.0)));
        // Gap between components.
        assert!(!index.intersects(&point!(x: 150.0, y: 150.0)));
    }

    #[test]
    fn random_grid_matches_plain_predicates() {
        // Mix of orientations, holes, and nested components; dense grid includes edge/vertex hits.
        let mp: MultiPolygon<f64> = wkt!(
            MULTIPOLYGON(
                ((0.0 0.0, 30.0 0.0, 30.0 30.0, 0.0 30.0, 0.0 0.0),
                 (10.0 10.0, 10.0 20.0, 20.0 20.0, 20.0 10.0, 10.0 10.0),
                 (22.0 22.0, 22.0 26.0, 26.0 26.0, 26.0 22.0, 22.0 22.0)),
                ((40.0 40.0, 40.0 70.0, 70.0 70.0, 70.0 40.0, 40.0 40.0),
                 (50.0 50.0, 60.0 50.0, 60.0 60.0, 50.0 60.0, 50.0 50.0))
            )
        );
        let mut coords = Vec::new();
        for i in -20..=90 {
            for j in -20..=90 {
                // Quarter steps land exactly on the integer-coordinate edges/vertices.
                coords.push(Coord {
                    x: i as f64 / 2.0,
                    y: j as f64 / 2.0,
                });
                // And slightly offset points for near-boundary cases.
                coords.push(Coord {
                    x: i as f64 / 2.0 + 1e-9,
                    y: j as f64 / 2.0 - 1e-9,
                });
            }
        }
        assert_matches_plain(&mp, &coords);
    }

    #[test]
    fn many_rings_falls_back_to_heap_accumulators() {
        // More than STACK_RING_ACC rings to exercise the heap fallback path.
        let exterior = vec![
            Coord { x: 0.0, y: 0.0 },
            Coord { x: 1000.0, y: 0.0 },
            Coord {
                x: 1000.0,
                y: 1000.0,
            },
            Coord { x: 0.0, y: 1000.0 },
            Coord { x: 0.0, y: 0.0 },
        ];
        let mut interiors = Vec::new();
        for k in 0..(STACK_RING_ACC as i32 + 4) {
            let cx = 20.0 + (k % 5) as f64 * 15.0;
            let cy = 20.0 + (k / 5) as f64 * 15.0;
            interiors.push(geo_types::LineString::new(vec![
                Coord { x: cx, y: cy },
                Coord { x: cx + 2.0, y: cy },
                Coord {
                    x: cx + 2.0,
                    y: cy + 2.0,
                },
                Coord { x: cx, y: cy + 2.0 },
                Coord { x: cx, y: cy },
            ]));
        }
        let mp = MultiPolygon::new(vec![geo_types::Polygon::new(
            geo_types::LineString::new(exterior),
            interiors,
        )]);
        let index = IntervalTreeMultiPolygon::new(&mp);

        // Center of the shell, away from all holes: inside.
        assert!(index.contains(&point!(x: 500.0, y: 500.0)));
        // Inside one of the small holes (first hole at ~(20,20)-(22,22)).
        assert!(!index.contains(&point!(x: 21.0, y: 21.0)));
        assert_matches_plain(
            &mp,
            &[
                Coord { x: 500.0, y: 500.0 },
                Coord { x: 21.0, y: 21.0 },
                Coord { x: 20.0, y: 20.0 },
                Coord { x: -5.0, y: -5.0 },
                Coord {
                    x: 1000.0,
                    y: 500.0,
                },
            ],
        );
    }
}
