//! Consistency tests for the optimized `relate` path on `PreparedGeometry`, and for the
//! `IntervalTreeMultiPolygon` point index.
//!
//! `PreparedGeometry` caches a topology graph for reuse across many `relate` calls. That cache is
//! allowed to change *how* the work is done, but never the resulting `IntersectionMatrix` — nor
//! the `Contains` / `Intersects` answers of the point index. These tests pin that down for the
//! awkward cases: tracks running along the boundary, starting or ending on a vertex, touching
//! end to end, single-point tracks, pings exactly on vertices or edges, pings a hair away from
//! the boundary, polygons with lake holes, and island polygons inside lakes / enclaves outside
//! the main body.

use crate::indexed::IntervalTreeMultiPolygon;
use crate::{Contains, Geometry, Intersects, PreparedGeometry, Relate};
use crate::{MultiPolygon, Point, Polygon};

/// A district with a lake, and an island inside that lake, plus a detached enclave.
fn lake_district() -> MultiPolygon<f64> {
    crate::wkt! {
        MULTIPOLYGON(
            // main body with a lake hole
            ((0. 0., 12. 0., 12. 12., 0. 12., 0. 0.),
             (4. 4., 4. 8., 8. 8., 8. 4., 4. 4.)),
            // island inside the lake
            ((5. 5., 7. 5., 7. 7., 5. 7., 5. 5.)),
            // detached enclave
            ((20. 20., 24. 20., 24. 24., 20. 24., 20. 20.))
        )
    }
}

fn triangle() -> MultiPolygon<f64> {
    crate::wkt! {
        MULTIPOLYGON(((0. 0., 6. 0., 3. 6., 0. 0.)))
    }
}

fn tracks() -> Vec<Geometry<f64>> {
    vec![
        // well inside
        crate::wkt!(LINESTRING(1. 1., 2. 2.)).into(),
        // crossing the shell
        crate::wkt!(LINESTRING(-1. 1., 2. 1.)).into(),
        // running along the shell, exactly on the boundary
        crate::wkt!(LINESTRING(0. 3., 0. 6., 0. 9.)).into(),
        // along the lake shore (hole boundary)
        crate::wkt!(LINESTRING(4. 5., 4. 6., 4. 7.)).into(),
        // start and end on vertices of the shell
        crate::wkt!(LINESTRING(0. 0., 12. 0.)).into(),
        // ending on the lake vertex
        crate::wkt!(LINESTRING(2. 4., 4. 4.)).into(),
        // end to end, both on the boundary
        crate::wkt!(LINESTRING(12. 0., 12. 12.)).into(),
        // single point track, on a vertex
        crate::wkt!(LINESTRING(0. 0., 0. 0.)).into(),
        // single point track, in the interior
        crate::wkt!(LINESTRING(1. 1., 1. 1.)).into(),
        // inside the lake (exterior of the polygon)
        crate::wkt!(LINESTRING(4.2 4.2, 4.4 4.4)).into(),
        // on the island inside the lake
        crate::wkt!(LINESTRING(5. 5., 6. 6.)).into(),
        // inside the detached enclave
        crate::wkt!(LINESTRING(21. 21., 22. 22.)).into(),
        // entirely outside
        crate::wkt!(LINESTRING(-6. -6., -4. -4.)).into(),
        // diagonal through a shell corner
        crate::wkt!(LINESTRING(-1. -1., 1. 1.)).into(),
        // line that ends just short of the boundary
        crate::wkt!(LINESTRING(0.3 0.3, 2. 2.)).into(),
        // line collinear with the whole bottom edge
        crate::wkt!(LINESTRING(0. 0., 12. 0.)).into(),
        // line touching at one point of the boundary
        crate::wkt!(LINESTRING(-2. 6., 0. 6.)).into(),
        // line on the island's edge
        crate::wkt!(LINESTRING(5. 5., 7. 5.)).into(),
        // track crossing the lake hole
        crate::wkt!(LINESTRING(2. 6., 10. 6.)).into(),
        // empty-ish degenerate
        crate::wkt!(LINESTRING(4. 4., 4. 4.)).into(),
    ]
}

fn pings() -> Vec<Geometry<f64>> {
    vec![
        crate::wkt!(POINT(1. 1.)).into(),
        crate::wkt!(POINT(0. 6.)).into(),
        crate::wkt!(POINT(0. 0.)).into(),
        crate::wkt!(POINT(12. 12.)).into(),
        crate::wkt!(POINT(4. 6.)).into(),
        crate::wkt!(POINT(8. 6.)).into(),
        crate::wkt!(POINT(6. 6.)).into(),
        crate::wkt!(POINT(5. 5.)).into(),
        crate::wkt!(POINT(6. 4.999_999_999_999_999)).into(),
        crate::wkt!(POINT(6. 4.000_000_000_000_001)).into(),
        crate::wkt!(POINT(0.000_000_000_000_001 6.)).into(),
        crate::wkt!(POINT(-0.000_000_000_000_001 6.)).into(),
        crate::wkt!(POINT(20. 20.)).into(),
        crate::wkt!(POINT(22. 22.)).into(),
        crate::wkt!(POINT(10. 10.)).into(),
        crate::wkt!(POINT(4.5 6.0)).into(),
        crate::wkt!(POINT(3. 3.)).into(),
    ]
}

fn multi_from(geom: &Geometry<f64>) -> MultiPolygon<f64> {
    match geom {
        Geometry::Polygon(p) => MultiPolygon::new(vec![p.clone()]),
        Geometry::MultiPolygon(m) => m.clone(),
        other => panic!("expected areal geometry, got {other:?}"),
    }
}

fn check_prepared_relate(district: &Geometry<f64>, tracks: &[Geometry<f64>]) {
    // Prepared geometry, owned just like the service keeps it.
    let prepared: PreparedGeometry<'static, Geometry<f64>> =
        PreparedGeometry::from(district.clone());
    // Same district as a plain, unprepared geometry.
    for track in tracks {
        // `track.relate(district)` and `district.relate(track)` are transposes of one another;
        // both are computed and compared against the prepared equivalents.
        assert_eq!(
            track.relate(&prepared),
            track.relate(district),
            "prepared district as the second argument disagreed for track {track:?}"
        );
        assert_eq!(
            prepared.relate(track),
            district.relate(track),
            "prepared district as the first argument disagreed for track {track:?}"
        );
    }

    // Also exercise a prepared *track*, which has its own cached graph.
    for track in tracks {
        let prepared_track: PreparedGeometry<'static, Geometry<f64>> =
            PreparedGeometry::from(track.clone());
        assert_eq!(
            prepared_track.relate(district),
            track.relate(district),
            "prepared track as the first argument disagreed for track {track:?}"
        );
        assert_eq!(
            prepared_track.relate(&prepared),
            track.relate(district),
            "both prepared disagreed for track {track:?}"
        );
        assert_eq!(
            prepared.relate(&prepared_track),
            district.relate(track),
            "both prepared, arguments swapped, disagreed for track {track:?}"
        );
    }
}

fn check_index(district: &Geometry<f64>, pings: &[Geometry<f64>]) {
    let mp = multi_from(district);
    let index = IntervalTreeMultiPolygon::new(&mp);
    for ping in pings {
        let Geometry::Point(p) = ping else {
            panic!("ping is not a point: {ping:?}")
        };
        assert_eq!(
            index.contains(p),
            mp.contains(p),
            "indexed contains disagreed with MultiPolygon::contains at {p:?} for {district:?}"
        );
        assert_eq!(
            index.intersects(p),
            mp.intersects(p),
            "indexed intersects disagreed with MultiPolygon::intersects at {p:?} for {district:?}"
        );

        // `contains` is true exactly when the point is in the region's interior.
        let rel = mp.relate(p);
        assert_eq!(
            index.contains(p),
            rel.is_contains(),
            "indexed contains disagreed with Relate at {p:?}"
        );
        // `intersects` means "not in the exterior", which is exactly what `containment` reports.
        assert_eq!(
            index.intersects(p),
            index.containment((*p).into()) != crate::coordinate_position::CoordPos::Outside,
            "indexed intersects disagreed with index containment at {p:?}"
        );
    }
}

#[test]
fn prepared_relate_matches_unprepared_for_lake_district() {
    check_prepared_relate(&lake_district().into(), &tracks());
}

#[test]
fn prepared_relate_matches_unprepared_for_triangle() {
    check_prepared_relate(&triangle().into(), &tracks());
}

#[test]
fn prepared_relate_matches_unprepared_for_self() {
    // A district related to itself, where every segment is collinear with the other geometry.
    let district: Geometry<f64> = lake_district().into();
    let prepared: PreparedGeometry<'static, Geometry<f64>> =
        PreparedGeometry::from(district.clone());
    assert_eq!(prepared.relate(&district), district.relate(&district));
    assert_eq!(district.relate(&prepared), district.relate(&district));
}

#[test]
fn prepared_relate_matches_unprepared_for_vertex_start_and_end() {
    let district: Geometry<f64> = lake_district().into();
    let tracks: Vec<Geometry<f64>> = vec![
        crate::wkt!(LINESTRING(0. 0., 1. 1., 0. 0.)).into(),
        crate::wkt!(LINESTRING(12. 12., 12. 0., 0. 0.)).into(),
        crate::wkt!(LINESTRING(4. 4., 8. 4., 8. 8., 4. 8., 4. 4.)).into(),
        crate::wkt!(LINESTRING(5. 5., 5. 7., 7. 7., 7. 5., 5. 5.)).into(),
    ];
    check_prepared_relate(&district, &tracks);
}

#[test]
fn index_matches_plain_predicates_for_lake_district() {
    check_index(&lake_district().into(), &pings());
}

#[test]
fn index_matches_plain_predicates_for_triangle() {
    check_index(&triangle().into(), &pings());
}

/// When polygons in the `MultiPolygon` overlap or share boundary, `MultiPolygon::contains` /
/// `intersects` use the "any polygon" rule, while `MultiPolygon::coordinate_position` (used by
/// `Relate`) applies the mod-2 rule across polygons. The index must match each of them:
/// `Contains`/`Intersects` the former, `containment()` the latter.
#[test]
fn index_matches_plain_predicates_for_overlapping_polygons() {
    let mp: MultiPolygon<f64> = crate::wkt! {
        MULTIPOLYGON(
            ((0. 0., 10. 0., 10. 10., 0. 10., 0. 0.)),
            ((5. 5., 15. 5., 15. 15., 5. 15., 5. 5.))
        )
    };
    let index = IntervalTreeMultiPolygon::new(&mp);
    let probes = [
        crate::coord! { x: 10., y: 7. }, // boundary of one polygon, inside the other
        crate::coord! { x: 5., y: 7. },  // boundary of one polygon, inside the other
        crate::coord! { x: 10., y: 5. }, // vertex shared by both polygons' boundaries
        crate::coord! { x: 7.5, y: 7.5 }, // interior of the overlap
        crate::coord! { x: 1., y: 1. },  // interior of one polygon only
        crate::coord! { x: 14., y: 14. }, // interior of the other polygon only
        crate::coord! { x: -1., y: -1. }, // exterior of both
    ];
    for c in probes {
        let p = Point::from(c);
        assert_eq!(
            index.contains(&p),
            mp.contains(&p),
            "indexed contains at {c:?}"
        );
        assert_eq!(
            index.intersects(&p),
            mp.intersects(&p),
            "indexed intersects at {c:?}"
        );
        // The point locator used by `PreparedGeometry`'s relate path must agree with the
        // `coordinate_position` reference implementation instead.
        use crate::coordinate_position::CoordinatePosition;
        assert_eq!(
            index.containment(c),
            mp.coordinate_position(&c),
            "indexed containment (mod-2 semantics) at {c:?}"
        );
    }
}

#[test]
fn index_handles_single_coordinate_ring() {
    // A ring with a single coordinate (degenerate hole) must behave like the plain predicate.
    let poly: Polygon<f64> = crate::wkt!(POLYGON(
        (0. 0., 4. 0., 4. 4., 0. 4., 0. 0.),
        (2. 2., 2. 2.)
    ));
    let mp = MultiPolygon::new(vec![poly]);
    let index = IntervalTreeMultiPolygon::new(&mp);
    let points = [
        crate::coord! { x: 2., y: 2. },
        crate::coord! { x: 1., y: 1. },
    ];
    for c in points {
        assert_eq!(index.containment(c), mp.coordinate_position_of(c));
    }
}

/// Small helper so the degenerate-ring test can read naturally.
trait CoordinatePositionExt {
    fn coordinate_position_of(&self, c: crate::Coord<f64>) -> crate::coordinate_position::CoordPos;
}

impl CoordinatePositionExt for MultiPolygon<f64> {
    fn coordinate_position_of(&self, c: crate::Coord<f64>) -> crate::coordinate_position::CoordPos {
        use crate::coordinate_position::CoordinatePosition;
        self.coordinate_position(&c)
    }
}

#[test]
fn index_matches_plain_predicates_on_outside_point() {
    let mp: MultiPolygon<f64> = crate::wkt! {
        MULTIPOLYGON(((0. 0., 4. 0., 4. 4., 0. 4., 0. 0.)))
    };
    let index = IntervalTreeMultiPolygon::new(&mp);
    assert!(!index.contains(&Point::new(5., 5.)));
    assert!(!index.intersects(&Point::new(5., 5.)));
}
