use std::cmp::Ordering;
use std::ops::ControlFlow;

use geo_types::{Coord, Line, MultiPolygon, Polygon};
use sif_itree::ITree;

use crate::algorithm::kernels::Kernel;
use crate::coordinate_position::CoordPos;
use crate::intersects::value_in_between;
use crate::{GeoNum, GeometryCow, LinesIter, Orientation};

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
    /// Index of the ring this segment belongs to in [`IntervalTreeMultiPolygon::rings`].
    ring_id: u32,
    segment: (Coord<T>, Coord<T>),
    /// Pre-computed maximum x-coordinate of the segment endpoints.
    /// Used for early rejection of segments that don't extend far enough right.
    /// This avoids computing max(seg.0.x, seg.1.x) for every point query.
    x_max: T,
}

/// Static description of one ring of the indexed geometry.
#[derive(Clone)]
struct RingInfo<T: GeoNum> {
    /// A ring consisting of a single coordinate has no segments; the reference
    /// ring test treats it as a point boundary, so remember the coordinate.
    singleton: Option<Coord<T>>,
}

/// Static description of one polygon: its exterior ring and its interior rings (holes).
#[derive(Clone, Default)]
struct PolygonInfo {
    exterior: u32,
    holes: Vec<u32>,
}

/// Per-ring winding/boundary state accumulated during a single tree query.
#[derive(Clone, Copy, Default)]
struct RingAcc {
    winding: i32,
    on_boundary: bool,
}

/// A [`MultiPolygon`] backed by an [interval tree] for fast point-in-polygon containment queries.
///
/// Use this when you need to test many points against the same fixed (Multi)Polygon — for example,
/// classifying a large point cloud against administrative boundaries, or repeatedly probing a
/// single complex polygon. The index is built once from a [`MultiPolygon`] and amortises its
/// construction cost across subsequent queries; for one-off checks, the plain
/// [`Contains`](crate::Contains) implementation on `MultiPolygon` is preferable.
///
/// Internally, every line segment from each ring (exterior and interior) is stored in an interval
/// tree keyed by its y-extent, together with its ring identity and precomputed maximum x. A point
/// query visits only those segments whose y-interval covers the query point's y, applies an x-based
/// early rejection, and runs the same robust winding-number test as
/// [`coord_pos_relative_to_ring`](crate::coordinate_position::coord_pos_relative_to_ring).
///
/// Crucially, winding is accumulated **per ring**, and rings are combined with the same
/// exterior/hole rules as the plain [`Polygon`] predicates. This makes the result independent of
/// ring orientation: a lake represented by a hole ring wound the same direction as its shell is
/// still excluded, an island inside a lake is still included, and disjoint parts / exclaves are
/// handled as separate polygons.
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
    rings: Vec<RingInfo<T>>,
    polygons: Vec<PolygonInfo>,
}

impl<T: GeoNum> IntervalTreeMultiPolygon<T> {
    pub fn new(mp: &MultiPolygon<T>) -> Self {
        Self::from_polygons(mp.0.iter())
    }

    /// Build an index for a single [`Polygon`].
    pub(crate) fn from_polygon(polygon: &Polygon<T>) -> Self {
        Self::from_polygons(std::iter::once(polygon))
    }

    /// Build an index for the areal geometry backing a [`GeometryCow`], if it is a
    /// `Polygon`/`MultiPolygon`. Other geometry types return `None` so callers can fall back to
    /// the linear-scan [`CoordinatePosition`](crate::coordinate_position::CoordinatePosition).
    pub(crate) fn from_geometry_cow<'a>(cow: &GeometryCow<'a, T>) -> Option<Self> {
        match cow {
            GeometryCow::Polygon(polygon) => Some(Self::from_polygon(polygon)),
            GeometryCow::MultiPolygon(multi_polygon) => Some(Self::new(multi_polygon)),
            _ => None,
        }
    }

    fn from_polygons<'a, I>(polygons: I) -> Self
    where
        I: Iterator<Item = &'a Polygon<T>>,
        T: 'a,
    {
        let mut rings: Vec<RingInfo<T>> = Vec::new();
        let mut polygon_infos: Vec<PolygonInfo> = Vec::new();
        let mut items: Vec<sif_itree::Item<YValue<T>, YIntervalSegment<T>>> = Vec::new();

        for polygon in polygons {
            let exterior_id = rings.len() as u32;
            rings.push(RingInfo {
                singleton: if polygon.exterior().0.len() == 1 {
                    Some(polygon.exterior()[0])
                } else {
                    None
                },
            });
            items.extend(
                polygon
                    .exterior()
                    .lines_iter()
                    .map(|line| Self::create_segment(exterior_id, line)),
            );

            let mut holes = Vec::new();
            for hole in polygon.interiors() {
                let hole_id = rings.len() as u32;
                rings.push(RingInfo {
                    singleton: if hole.0.len() == 1 {
                        Some(hole[0])
                    } else {
                        None
                    },
                });
                holes.push(hole_id);
                items.extend(
                    hole.lines_iter()
                        .map(|line| Self::create_segment(hole_id, line)),
                );
            }

            polygon_infos.push(PolygonInfo {
                exterior: exterior_id,
                holes,
            });
        }

        Self {
            y_interval_tree: ITree::new(items),
            rings,
            polygons: polygon_infos,
        }
    }

    fn create_segment(
        ring_id: u32,
        line: Line<T>,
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
                ring_id,
                segment: (p1, p2),
                x_max,
            },
        )
    }

    /// Run the y-interval query and accumulate the winding number / boundary flag for every ring
    /// into `acc` (one entry per ring, in ring order).
    fn query_ring_accumulators(&self, coord: Coord<T>, acc: &mut [RingAcc]) {
        let point_y = YValue::from(coord.y);

        let _ = self
            .y_interval_tree
            .query(point_y..=point_y, |(_, segment)| -> ControlFlow<()> {
                // Early rejection: segment must extend to the right of point
                if segment.x_max < coord.x {
                    return ControlFlow::Continue(());
                }

                let ring = &mut acc[segment.ring_id as usize];
                let (seg_start, seg_end) = segment.segment;

                // Apply the exact Edge Crossing Rules from
                // `coord_pos_relative_to_ring`, using the same robust orientation kernel.
                if seg_start.y <= coord.y {
                    if seg_end.y >= coord.y {
                        let o = <T>::Ker::orient2d(seg_start, seg_end, coord);
                        if o == Orientation::CounterClockwise && seg_end.y != coord.y {
                            ring.winding += 1;
                        } else if o == Orientation::Collinear
                            && value_in_between(coord.x, seg_start.x, seg_end.x)
                        {
                            // Point on this ring's boundary.
                            ring.on_boundary = true;
                        }
                    }
                } else {
                    let o = <T>::Ker::orient2d(seg_start, seg_end, coord);
                    if o == Orientation::Clockwise {
                        ring.winding -= 1;
                    } else if o == Orientation::Collinear
                        && value_in_between(coord.x, seg_start.x, seg_end.x)
                    {
                        // Point on this ring's boundary.
                        ring.on_boundary = true;
                    }
                }

                ControlFlow::Continue(())
            });
    }

    /// Run the ring query with per-ring accumulators stored on the stack for the common case of
    /// a handful of rings, falling back to the heap only for geometries with very many rings.
    fn with_ring_acc<F, R>(&self, coord: Coord<T>, f: F) -> R
    where
        F: FnOnce(&[RingAcc]) -> R,
    {
        const STACK_RINGS: usize = 32;
        let mut stack = [RingAcc::default(); STACK_RINGS];
        if self.rings.len() <= STACK_RINGS {
            self.query_ring_accumulators(coord, &mut stack[..self.rings.len()]);
            f(&stack[..self.rings.len()])
        } else {
            let mut heap = vec![RingAcc::default(); self.rings.len()];
            self.query_ring_accumulators(coord, &mut heap);
            f(&heap)
        }
    }

    /// Position of one ring, matching [`coord_pos_relative_to_ring`].
    fn ring_position(&self, ring_id: u32, coord: Coord<T>, acc: &[RingAcc]) -> CoordPos {
        let ring_info = &self.rings[ring_id as usize];
        if let Some(singleton) = ring_info.singleton {
            return if singleton == coord {
                CoordPos::OnBoundary
            } else {
                CoordPos::Outside
            };
        }
        let ring_acc = &acc[ring_id as usize];
        if ring_acc.on_boundary {
            CoordPos::OnBoundary
        } else if ring_acc.winding != 0 {
            CoordPos::Inside
        } else {
            CoordPos::Outside
        }
    }

    /// Position of one polygon using the exterior/hole rule of
    /// [`Polygon::calculate_coordinate_position`](crate::coordinate_position::CoordinatePosition),
    /// with a fresh boundary count (the `Polygon::coordinate_position` entry point applies the
    /// mod-2 rule to that single polygon).
    fn polygon_position(
        &self,
        polygon: &PolygonInfo,
        coord: Coord<T>,
        acc: &[RingAcc],
    ) -> CoordPos {
        match self.ring_position(polygon.exterior, coord, acc) {
            CoordPos::Outside => CoordPos::Outside,
            // The exterior boundary contributes exactly one boundary incidence.
            CoordPos::OnBoundary => CoordPos::OnBoundary,
            CoordPos::Inside => {
                for &hole_id in &polygon.holes {
                    match self.ring_position(hole_id, coord, acc) {
                        CoordPos::Outside => {}
                        CoordPos::OnBoundary => return CoordPos::OnBoundary,
                        CoordPos::Inside => return CoordPos::Outside,
                    }
                }
                CoordPos::Inside
            }
        }
    }

    /// Combined position for the whole indexed `MultiPolygon`, using the same per-polygon
    /// `contains`/`intersects` semantics as the plain trait impls: any polygon strictly inside
    /// wins as `Inside`; otherwise any polygon touching its boundary yields `OnBoundary`;
    /// everything else is `Outside`.
    ///
    /// This is what the [`Contains`] (`== Inside`) and [`Intersects`] (`!= Outside`) trait
    /// implementations are built on.
    pub(crate) fn containment(&self, coord: Coord<T>) -> CoordPos {
        self.with_ring_acc(coord, |acc| {
            let mut any_boundary = false;
            for polygon in &self.polygons {
                match self.polygon_position(polygon, coord, acc) {
                    CoordPos::Inside => return CoordPos::Inside,
                    CoordPos::OnBoundary => any_boundary = true,
                    CoordPos::Outside => {}
                }
            }
            if any_boundary {
                CoordPos::OnBoundary
            } else {
                CoordPos::Outside
            }
        })
    }

    /// Exact [`CoordinatePosition`](crate::coordinate_position::CoordinatePosition) result for
    /// the indexed geometry, replicating the shared-accumulator / mod-2 aggregation of
    /// `MultiPolygon::coordinate_position` (and, for a one-polygon index,
    /// `Polygon::coordinate_position`).
    ///
    /// Used by the relate graph's isolated-component labelling so that indexed point probes are
    /// byte-for-byte equivalent to the linear-scan predicates they replace.
    pub(crate) fn exact_coordinate_position(&self, coord: Coord<T>) -> CoordPos {
        self.with_ring_acc(coord, |acc| {
            let mut is_inside = false;
            let mut boundary_count = 0usize;

            // `MultiPolygon::calculate_coordinate_position` feeds one shared pair of accumulators
            // into every polygon; a `return` inside `Polygon::calculate_coordinate_position` only
            // skips the remainder of that polygon, so model it with a per-polygon helper.
            for polygon in &self.polygons {
                self.accumulate_polygon(polygon, coord, acc, &mut is_inside, &mut boundary_count);
            }

            finalize_position(boundary_count, is_inside)
        })
    }

    /// Mirror of [`Polygon::calculate_coordinate_position`] writing into shared accumulators.
    fn accumulate_polygon(
        &self,
        polygon: &PolygonInfo,
        coord: Coord<T>,
        acc: &[RingAcc],
        is_inside: &mut bool,
        boundary_count: &mut usize,
    ) {
        match self.ring_position(polygon.exterior, coord, acc) {
            CoordPos::Outside => {}
            CoordPos::OnBoundary => *boundary_count += 1,
            CoordPos::Inside => {
                for &hole_id in &polygon.holes {
                    match self.ring_position(hole_id, coord, acc) {
                        CoordPos::Outside => {}
                        CoordPos::OnBoundary => {
                            *boundary_count += 1;
                            return;
                        }
                        CoordPos::Inside => {
                            // Point is inside a hole: this polygon contributes nothing.
                            return;
                        }
                    }
                }
                *is_inside = true;
            }
        }
    }
}

fn finalize_position(boundary_count: usize, is_inside: bool) -> CoordPos {
    // “The boundary of an arbitrary collection of geometries whose interiors are disjoint
    // consists of geometries drawn from the boundaries of the element geometries by the
    // application of the ‘mod 2’ union rule” ― OpenGIS SFA § 6.1.15.1
    if boundary_count % 2 == 1 {
        CoordPos::OnBoundary
    } else if is_inside {
        CoordPos::Inside
    } else {
        CoordPos::Outside
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::coordinate_position::CoordinatePosition;
    use crate::{Contains, CoordsIter, Intersects};
    use geo_types::{LineString, MultiPolygon, Polygon};

    fn assert_index_matches_plain(mp: &MultiPolygon<f64>, coords: &[Coord<f64>]) {
        let index = IntervalTreeMultiPolygon::new(mp);
        for coord in coords {
            // Public trait semantics: per-polygon OR of strict containment / non-outside.
            assert_eq!(
                index.contains(coord),
                mp.contains(coord),
                "contains mismatch at {coord:?}"
            );
            assert_eq!(
                index.intersects(coord),
                mp.intersects(coord),
                "intersects mismatch at {coord:?}"
            );
            // Internal oracle used by the relate labelling must match the whole-geometry
            // CoordinatePosition (shared accumulators + mod-2 boundary rule).
            assert_eq!(
                index.exact_coordinate_position(*coord),
                mp.coordinate_position(coord),
                "exact position mismatch at {coord:?}"
            );
            // The ring accumulator's priority combination must agree with the trait booleans.
            let combined = index.containment(*coord);
            assert_eq!(combined == CoordPos::Inside, index.contains(coord));
            assert_eq!(combined != CoordPos::Outside, index.intersects(coord));
        }
    }

    #[test]
    fn same_orientation_hole_is_excluded() {
        // Regression: the old single global winding sum counted a hole wound the same way as
        // its shell as part of the interior (the production data had three CCW lake rings in a
        // CCW shell, producing hundreds of false "inside lake" answers).
        let mp: MultiPolygon<f64> = crate::wkt!(MULTIPOLYGON((
            (0.0 0.0, 10.0 0.0, 10.0 10.0, 0.0 10.0, 0.0 0.0),
            (2.0 2.0, 8.0 2.0, 8.0 8.0, 2.0 8.0, 2.0 2.0)
        )));
        assert_index_matches_plain(
            &mp,
            &[
                Coord { x: 5.0, y: 5.0 },   // inside the same-orientation hole
                Coord { x: 1.0, y: 1.0 },   // solid shell interior
                Coord { x: 9.0, y: 5.0 },   // solid shell interior
                Coord { x: 2.0, y: 5.0 },   // hole edge
                Coord { x: 2.0, y: 2.0 },   // hole vertex
                Coord { x: 0.0, y: 5.0 },   // shell edge
                Coord { x: 0.0, y: 0.0 },   // shell vertex
                Coord { x: 10.0, y: 10.0 }, // shell vertex
                Coord {
                    x: 2.0 + 1e-9,
                    y: 5.0,
                },
                Coord {
                    x: 2.0 - 1e-9,
                    y: 5.0,
                },
                Coord {
                    x: 5.0,
                    y: 5.0 + 1e-9,
                },
                Coord { x: -1.0, y: -1.0 }, // outside
            ],
        );
        let index = IntervalTreeMultiPolygon::new(&mp);
        assert!(!index.contains(&crate::Point::new(5.0, 5.0)));
        assert!(!index.contains(&crate::Point::new(2.0, 5.0))); // boundary is not contained
        assert!(index.intersects(&crate::Point::new(2.0, 5.0)));
        assert!(index.contains(&crate::Point::new(1.0, 1.0)));
    }

    #[test]
    fn both_orientations_of_hole_work() {
        // CCW hole (same orientation as the CCW shell): the production bug condition.
        let same_orientation: MultiPolygon<f64> = crate::wkt!(MULTIPOLYGON((
            (0.0 0.0, 10.0 0.0, 10.0 10.0, 0.0 10.0, 0.0 0.0),
            (2.0 2.0, 8.0 2.0, 8.0 8.0, 2.0 8.0, 2.0 2.0)
        )));
        // CW hole (standard OGC orientation).
        let opposite_orientation: MultiPolygon<f64> = crate::wkt!(MULTIPOLYGON((
            (0.0 0.0, 10.0 0.0, 10.0 10.0, 0.0 10.0, 0.0 0.0),
            (2.0 2.0, 2.0 8.0, 8.0 8.0, 8.0 2.0, 2.0 2.0)
        )));
        for mp in [&same_orientation, &opposite_orientation] {
            let index = IntervalTreeMultiPolygon::new(mp);
            assert!(!index.contains(&crate::Point::new(5.0, 5.0))); // hole interior
            assert!(index.contains(&crate::Point::new(1.0, 1.0))); // solid shell
            assert!(index.intersects(&crate::Point::new(2.0, 5.0))); // hole edge
            assert_eq!(
                index.exact_coordinate_position(Coord { x: 5.0, y: 5.0 }),
                mp.coordinate_position(&Coord { x: 5.0, y: 5.0 })
            );
        }
    }

    #[test]
    fn island_in_lake_and_exclave() {
        // Main shell with a same-orientation lake hole; an island polygon sits inside the lake
        // and itself has a hole; a separate exclave lies far outside the main shell.
        let mp: MultiPolygon<f64> = crate::wkt!(MULTIPOLYGON((
            (0.0 0.0, 20.0 0.0, 20.0 20.0, 0.0 20.0, 0.0 0.0),
            (5.0 5.0, 15.0 5.0, 15.0 15.0, 5.0 15.0, 5.0 5.0)
        ),(
            (8.0 8.0, 12.0 8.0, 12.0 12.0, 8.0 12.0, 8.0 8.0),
            (9.0 9.0, 9.0 11.0, 11.0 11.0, 11.0 9.0, 9.0 9.0)
        ),(
            (100.0 100.0, 104.0 100.0, 104.0 104.0, 100.0 104.0, 100.0 100.0)
        )));
        assert_index_matches_plain(
            &mp,
            &[
                Coord { x: 6.0, y: 6.0 },     // lake water -> outside district
                Coord { x: 8.5, y: 8.5 },     // island solid
                Coord { x: 10.0, y: 10.0 },   // island lake -> outside
                Coord { x: 10.0, y: 9.0 },    // island hole edge
                Coord { x: 9.0, y: 9.0 },     // island hole vertex
                Coord { x: 8.0, y: 8.0 },     // island shell vertex
                Coord { x: 102.0, y: 102.0 }, // exclave interior
                Coord { x: 100.0, y: 100.0 }, // exclave vertex
                Coord { x: 50.0, y: 50.0 },   // nowhere
                Coord { x: 5.0, y: 5.0 },     // main lake vertex
            ],
        );
        let index = IntervalTreeMultiPolygon::new(&mp);
        assert!(!index.contains(&crate::Point::new(6.0, 6.0)));
        assert!(index.contains(&crate::Point::new(8.5, 8.5)));
        assert!(!index.contains(&crate::Point::new(10.0, 10.0)));
        assert!(index.contains(&crate::Point::new(102.0, 102.0)));
    }

    #[test]
    fn degenerate_single_point_ring() {
        // A ring with one coordinate behaves like a point boundary, matching the reference
        // `coord_pos_relative_to_ring` special case.
        let ring = LineString::new(vec![Coord { x: 1.0, y: 2.0 }]);
        let poly = Polygon::new(ring.clone(), vec![]);
        let mp = MultiPolygon::new(vec![poly]);
        let index = IntervalTreeMultiPolygon::new(&mp);
        assert!(index.intersects(&Coord { x: 1.0, y: 2.0 }));
        assert!(!index.contains(&Coord { x: 1.0, y: 2.0 }));
        assert!(!index.intersects(&Coord {
            x: 1.0,
            y: 2.0 + 1e-12
        }));
    }

    #[test]
    fn randomized_rectangles_match_plain_predicates() {
        // Deterministic differential fuzzing over rectangles with randomly oriented holes and
        // random query points plus boundary snaps.
        struct Rng(u64);
        impl Rng {
            fn next_f64(&mut self) -> f64 {
                self.0 = self.0.wrapping_mul(6364136223846793005).wrapping_add(1);
                (self.0 >> 33) as f64 / (1u64 << 31) as f64
            }
            fn range(&mut self, lo: f64, hi: f64) -> f64 {
                lo + self.next_f64() * (hi - lo)
            }
            fn count(&mut self, max_exclusive: usize) -> usize {
                (self.next_f64() * max_exclusive as f64) as usize
            }
        }
        let mut rng = Rng(0x9e37_79b9_7f4a_7c15);
        let rect = |x0: f64, y0: f64, x1: f64, y1: f64, ccw: bool| {
            let coords = if ccw {
                vec![
                    Coord { x: x0, y: y0 },
                    Coord { x: x1, y: y0 },
                    Coord { x: x1, y: y1 },
                    Coord { x: x0, y: y1 },
                    Coord { x: x0, y: y0 },
                ]
            } else {
                vec![
                    Coord { x: x0, y: y0 },
                    Coord { x: x0, y: y1 },
                    Coord { x: x1, y: y1 },
                    Coord { x: x1, y: y0 },
                    Coord { x: x0, y: y0 },
                ]
            };
            LineString::new(coords)
        };

        for _ in 0..200 {
            let mut polygons = Vec::new();
            for _ in 0..1 + rng.count(3) {
                let cx = rng.range(-20.0, 20.0);
                let cy = rng.range(-20.0, 20.0);
                let hw = rng.range(2.0, 10.0);
                let hh = rng.range(2.0, 10.0);
                let exterior = rect(cx - hw, cy - hh, cx + hw, cy + hh, rng.next_f64() > 0.5);
                let mut holes = Vec::new();
                for _ in 0..rng.count(3) {
                    let hx = rng.range(cx - hw * 0.5, cx + hw * 0.5);
                    let hy = rng.range(cy - hh * 0.5, cy + hh * 0.5);
                    let hrw = rng.range(0.5, hw * 0.4);
                    let hrh = rng.range(0.5, hh * 0.4);
                    holes.push(rect(
                        hx - hrw,
                        hy - hrh,
                        hx + hrw,
                        hy + hrh,
                        rng.next_f64() > 0.5,
                    ));
                }
                polygons.push(Polygon::new(exterior, holes));
            }
            let mp = MultiPolygon::new(polygons);
            let mut coords = Vec::new();
            for _ in 0..120 {
                coords.push(Coord {
                    x: rng.range(-30.0, 30.0),
                    y: rng.range(-30.0, 30.0),
                });
            }
            // Snap queries to ring vertices and tiny offsets.
            for c in mp.coords_iter().take(200) {
                coords.push(c);
                if rng.next_f64() > 0.5 {
                    coords.push(Coord {
                        x: c.x + rng.range(-1e-9, 1e-9),
                        y: c.y + rng.range(-1e-9, 1e-9),
                    });
                }
            }
            assert_index_matches_plain(&mp, &coords);
        }
    }
}
