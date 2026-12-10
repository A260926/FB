use std::cmp::Ordering;
use std::ops::ControlFlow;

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
    /// The ring this segment belongs to, so winding numbers can be accumulated per ring.
    ring_id: usize,
    /// Pre-computed maximum x-coordinate of the segment endpoints.
    /// Used for early rejection of segments that don't extend far enough right.
    /// This avoids computing max(seg.0.x, seg.1.x) for every point query.
    x_max: T,
}

/// Describes one ring of the source [`MultiPolygon`].
struct RingInfo {
    /// Index of the owning polygon within the `MultiPolygon`.
    polygon_idx: usize,
    /// Whether this is the polygon's exterior (shell) ring, as opposed to a hole.
    is_exterior: bool,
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
/// tree keyed by its y-extent, together with its precomputed maximum x. A point query then visits
/// only those segments whose y-interval covers the query point's y, applies an x-based early
/// rejection, and runs a robust winding-number test on the survivors. This avoids the linear scan
/// over every segment that a naive ray cast would perform.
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
    rings: Vec<RingInfo>,
    /// Number of exterior rings, i.e. number of polygons in the source `MultiPolygon`.
    polygon_count: usize,
    /// Rings consisting of a single coordinate cannot produce segments; they are handled
    /// separately to stay consistent with [`coord_pos_relative_to_ring`](crate::coordinate_position::coord_pos_relative_to_ring).
    singleton_rings: Vec<(usize, Coord<T>)>,
}

impl<T: GeoNum> IntervalTreeMultiPolygon<T> {
    pub fn new(mp: &MultiPolygon<T>) -> Self {
        let mut rings = Vec::new();
        let mut singleton_rings = Vec::new();

        let mut segments = Vec::new();
        let mut ring_id = 0;

        for (polygon_idx, polygon) in mp.0.iter().enumerate() {
            for (ring_idx, ring) in std::iter::once(polygon.exterior())
                .chain(polygon.interiors().iter())
                .enumerate()
            {
                rings.push(RingInfo {
                    polygon_idx,
                    is_exterior: ring_idx == 0,
                });
                if ring.0.len() == 1 {
                    singleton_rings.push((ring_id, ring.0[0]));
                }
                for line in ring.lines_iter() {
                    segments.push(Self::create_segment(line, ring_id));
                }
                ring_id += 1;
            }
        }

        Self {
            y_interval_tree: ITree::new(segments),
            rings,
            polygon_count: mp.0.len(),
            singleton_rings,
        }
    }

    fn create_segment(
        line: Line<T>,
        ring_id: usize,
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
                ring_id,
                x_max,
            },
        )
    }

    /// Walks the interval tree once and computes the per-polygon position of `coord`.
    ///
    /// The result is a small stack-allocated buffer for the common case of a handful of polygons
    /// and a heap vector otherwise. `positions[i]` is the position of `coord` relative to
    /// `mp.0[i]`, computed exactly like `Polygon::calculate_coordinate_position`: a shell
    /// determines whether holes matter, and a hole can turn "inside" into "outside" or make the
    /// point a boundary point.
    fn polygon_positions(&self, coord: Coord<T>) -> PolygonPositions {
        // Winding number per ring, so that holes are evaluated independently of the shell's
        // orientation (an unoriented hole ring must still make its interior *outside* the
        // polygon, and a point on a hole's edge must be on the boundary).
        const INLINE_RINGS: usize = 32;
        const INLINE_POLYGONS: usize = 8;
        /// Everything that lives on the stack for the common case: `INLINE_RINGS` windings and
        /// boundary flags, and per-polygon positions/state.
        struct Scratch {
            windings: [i32; INLINE_RINGS],
            on_boundary: [bool; INLINE_RINGS],
            positions: [CoordPos; INLINE_POLYGONS],
            hole_resolved: [bool; INLINE_POLYGONS],
        }
        let mut heap_windings = Vec::new();
        let mut heap_boundary = Vec::new();
        let mut heap_positions = Vec::new();
        let mut heap_hole_resolved = Vec::new();
        let mut scratch = Scratch {
            windings: [0; INLINE_RINGS],
            on_boundary: [false; INLINE_RINGS],
            positions: [CoordPos::Outside; INLINE_POLYGONS],
            hole_resolved: [false; INLINE_POLYGONS],
        };

        let n_rings = self.rings.len();
        let (windings, on_boundary): (&mut [i32], &mut [bool]) = if n_rings <= INLINE_RINGS {
            (
                &mut scratch.windings[..n_rings],
                &mut scratch.on_boundary[..n_rings],
            )
        } else {
            heap_windings.resize(n_rings, 0);
            heap_boundary.resize(n_rings, false);
            (&mut heap_windings, &mut heap_boundary)
        };

        for &(ring_id, point) in &self.singleton_rings {
            if point == coord {
                on_boundary[ring_id] = true;
            }
        }

        // Query for segments whose Y-interval contains point.y
        let point_y = YValue::from(coord.y);

        let _: ControlFlow<CoordPos> =
            self.y_interval_tree
                .query(point_y..=point_y, |(_, segment)| {
                    // Early rejection: segment must extend to the right of point
                    if segment.x_max < coord.x {
                        return ControlFlow::Continue(());
                    }

                    let seg = segment.segment;
                    let ring_id = segment.ring_id;

                    // Apply winding number algorithm using robust predicates
                    let mut contribution = 0;
                    if seg.0.y <= coord.y {
                        if seg.1.y >= coord.y {
                            let o = <T>::Ker::orient2d(seg.0, seg.1, coord);
                            if o == Orientation::CounterClockwise && seg.1.y != coord.y {
                                contribution = 1;
                            } else if o == Orientation::Collinear
                                && value_in_between(coord.x, seg.0.x, seg.1.x)
                            {
                                // Point on boundary!
                                on_boundary[ring_id] = true;
                            }
                        }
                    } else {
                        let o = <T>::Ker::orient2d(seg.0, seg.1, coord);
                        if o == Orientation::Clockwise {
                            contribution = -1;
                        } else if o == Orientation::Collinear
                            && value_in_between(coord.x, seg.0.x, seg.1.x)
                        {
                            // Point on boundary!
                            on_boundary[ring_id] = true;
                        }
                    }

                    // Add the contribution directly: the winding order determines the sign
                    windings[ring_id] += contribution;
                    ControlFlow::Continue(())
                });

        let positions: &mut [CoordPos] = if self.polygon_count <= INLINE_POLYGONS {
            &mut scratch.positions[..self.polygon_count]
        } else {
            heap_positions.resize(self.polygon_count, CoordPos::Outside);
            &mut heap_positions
        };
        let hole_resolved: &mut [bool] = if self.polygon_count <= INLINE_POLYGONS {
            &mut scratch.hole_resolved[..self.polygon_count]
        } else {
            heap_hole_resolved.resize(self.polygon_count, false);
            &mut heap_hole_resolved
        };

        for (ring_id, ring) in self.rings.iter().enumerate() {
            let ring_pos = if on_boundary[ring_id] {
                CoordPos::OnBoundary
            } else if windings[ring_id] != 0 {
                CoordPos::Inside
            } else {
                CoordPos::Outside
            };

            let poly_idx = ring.polygon_idx;
            if ring.is_exterior {
                // A point on the shell is a boundary point of the polygon; its holes are not
                // considered any further, matching `Polygon::calculate_coordinate_position`.
                positions[poly_idx] = ring_pos;
                hole_resolved[poly_idx] = ring_pos != CoordPos::Inside;
                continue;
            }

            // Holes only matter when the point was strictly inside the shell, and only the
            // first hole that contains or touches the point determines the outcome. Being on a
            // hole's edge is a boundary position; being inside a hole puts the point in the
            // polygon's exterior.
            if positions[poly_idx] != CoordPos::Inside || hole_resolved[poly_idx] {
                continue;
            }
            match ring_pos {
                CoordPos::Outside => {}
                CoordPos::OnBoundary => {
                    positions[poly_idx] = CoordPos::OnBoundary;
                    hole_resolved[poly_idx] = true;
                }
                CoordPos::Inside => {
                    positions[poly_idx] = CoordPos::Outside;
                    hole_resolved[poly_idx] = true;
                }
            }
        }

        if self.polygon_count <= INLINE_POLYGONS {
            let mut positions = [CoordPos::Outside; INLINE_POLYGONS];
            positions[..self.polygon_count]
                .copy_from_slice(&scratch.positions[..self.polygon_count]);
            PolygonPositions::Inline {
                positions,
                len: self.polygon_count,
            }
        } else {
            PolygonPositions::Heap(heap_positions)
        }
    }

    /// Position relative to the `MultiPolygon` as a whole, following
    /// `MultiPolygon::coordinate_position` (the OpenGIS "mod 2" union rule). This is the
    /// semantics `Relate` uses.
    pub(crate) fn containment(&self, coord: Coord<T>) -> CoordPos {
        let positions = self.polygon_positions(coord);
        let mut any_inside = false;
        let mut boundary_count = 0usize;
        for &pos in positions.as_slice() {
            match pos {
                CoordPos::Inside => any_inside = true,
                CoordPos::OnBoundary => boundary_count += 1,
                CoordPos::Outside => {}
            }
        }
        if boundary_count % 2 == 1 {
            CoordPos::OnBoundary
        } else if any_inside {
            CoordPos::Inside
        } else {
            CoordPos::Outside
        }
    }

    /// Whether `coord` is strictly inside *any* polygon, following `MultiPolygon::contains`.
    pub(crate) fn contains_any_polygon(&self, coord: Coord<T>) -> bool {
        self.polygon_positions(coord)
            .as_slice()
            .iter()
            .any(|&pos| pos == CoordPos::Inside)
    }

    /// Whether `coord` is on the boundary of *any* polygon, following `MultiPolygon::intersects`
    /// (which reports `true` for interior or boundary points of any member polygon).
    pub(crate) fn intersects_any_polygon(&self, coord: Coord<T>) -> bool {
        self.polygon_positions(coord)
            .as_slice()
            .iter()
            .any(|&pos| pos != CoordPos::Outside)
    }
}

/// Per-polygon positions produced by `IntervalTreeMultiPolygon::polygon_positions`.
enum PolygonPositions {
    Inline {
        positions: [CoordPos; 8],
        len: usize,
    },
    Heap(Vec<CoordPos>),
}

impl PolygonPositions {
    fn as_slice(&self) -> &[CoordPos] {
        match self {
            PolygonPositions::Inline { positions, len } => &positions[..*len],
            PolygonPositions::Heap(positions) => positions,
        }
    }
}
