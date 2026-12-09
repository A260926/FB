//! End-to-end differential checks for the district assignment workload.
//!
//! These tests pin the task's correctness contract:
//!   * `PreparedGeometry::relate` yields exactly the same DE-9IM matrix as the raw geometry,
//!     in both argument orders (`track.relate(prepared)` and `prepared.relate(track)`);
//!   * `IntervalTreeMultiPolygon`'s `contains`/`intersects` agree point-by-point with the plain
//!     `MultiPolygon` predicates on every shipped ping.
//!
//! The WKT data lives next to the package (`tools/zonecheck/data`); when run from the package
//! root (the default for `cargo test -p zonecheck`) the relative path `data` works.

use geo::indexed::IntervalTreeMultiPolygon;
use geo::{Contains, Geometry, Intersects, MultiPolygon, PreparedGeometry, Relate};
use std::path::PathBuf;
use wkt::TryFromWkt;

fn data_dir() -> PathBuf {
    let mut candidates = vec![
        PathBuf::from("data"),
        PathBuf::from("tools/zonecheck/data"),
        PathBuf::from(env!("CARGO_MANIFEST_DIR")).join("data"),
    ];
    if let Ok(dir) = std::env::var("ZONECHECK_DATA_DIR") {
        candidates.insert(0, PathBuf::from(dir));
    }
    candidates
        .into_iter()
        .find(|p| p.join("districts.wkt").is_file())
        .expect("cannot locate tools/zonecheck/data")
}

fn load(path: &std::path::Path) -> Vec<Geometry<f64>> {
    let text = std::fs::read_to_string(path)
        .unwrap_or_else(|e| panic!("cannot read {}: {e}", path.display()));
    text.lines()
        .filter(|l| !l.trim().is_empty())
        .enumerate()
        .map(|(i, l)| {
            Geometry::<f64>::try_from_wkt_str(l)
                .unwrap_or_else(|e| panic!("{}:{}: bad WKT: {e}", path.display(), i + 1))
        })
        .collect()
}

fn to_multi(g: &Geometry<f64>) -> MultiPolygon<f64> {
    match g {
        Geometry::Polygon(p) => MultiPolygon::new(vec![p.clone()]),
        Geometry::MultiPolygon(m) => m.clone(),
        other => panic!("district is not areal: {other:?}"),
    }
}

#[test]
fn prepared_relate_matches_raw_in_both_orders() {
    let dir = data_dir();
    let districts = load(&dir.join("districts.wkt"));
    let tracks = load(&dir.join("tracks.wkt"));

    assert_eq!(districts.len(), 3);
    assert_eq!(tracks.len(), 384);

    for (di, district) in districts.iter().enumerate() {
        let prepared = PreparedGeometry::from(district.clone());

        for (ti, track) in tracks.iter().enumerate() {
            // track first, prepared district second — the production call order.
            let im_prepared = track.relate(&prepared);
            let im_raw = track.relate(district);
            assert_eq!(
                im_prepared, im_raw,
                "district {di} track {ti}: track.relate(prepared) != track.relate(raw)\n\
                 prepared={im_prepared:?}\nraw={im_raw:?}"
            );

            // Prepared district first, track second — the swapped call order.
            let im_prepared_rev = prepared.relate(track);
            let im_raw_rev = district.relate(track);
            assert_eq!(
                im_prepared_rev, im_raw_rev,
                "district {di} track {ti}: prepared.relate(track) != raw.relate(track)\n\
                 prepared={im_prepared_rev:?}\nraw={im_raw_rev:?}"
            );
        }
    }
}

#[test]
fn interval_index_matches_plain_predicates_on_all_pings() {
    let dir = data_dir();
    let districts = load(&dir.join("districts.wkt"));
    let pings = load(&dir.join("pings.wkt"));
    assert_eq!(pings.len(), 3263);

    for (di, district) in districts.iter().enumerate() {
        let mp = to_multi(district);
        let index = IntervalTreeMultiPolygon::new(&mp);

        for (pi, ping) in pings.iter().enumerate() {
            let Geometry::Point(p) = ping else {
                panic!("ping {pi} is not a POINT")
            };

            let plain_contains = mp.contains(p);
            let index_contains = index.contains(p);
            assert_eq!(
                index_contains, plain_contains,
                "district {di} ping {pi} at {:?}: index.contains={index_contains} plain={plain_contains}",
                p.0
            );

            let plain_intersects = mp.intersects(p);
            let index_intersects = index.intersects(p);
            assert_eq!(
                index_intersects, plain_intersects,
                "district {di} ping {pi} at {:?}: index.intersects={index_intersects} plain={plain_intersects}",
                p.0
            );
        }
    }
}

/// Task-mandated edge cases on small, hand-built geometries: tracks riding the boundary or a
/// lake shore, tracks starting/ending on vertices, closed tracks, single-point tracks, and
/// pings exactly on vertices/edges or infinitesimally close to them, with same-winding holes,
/// lake islands and exclaves.
#[test]
fn adversarial_edge_cases_match_reference() {
    fn geom(wkt: &str) -> Geometry<f64> {
        Geometry::<f64>::try_from_wkt_str(wkt).expect("valid wkt")
    }

    // District: CCW shell with a same-oriented (CCW) lake hole, an island polygon inside the
    // lake, and an exclave.
    let district = geom(
        "MULTIPOLYGON(\
         ((0 0, 100 0, 100 100, 0 100, 0 0), (40 40, 40 60, 60 60, 60 40, 40 40)),\
         ((45 45, 45 55, 55 55, 55 45, 45 45)),\
         ((200 200, 230 200, 230 230, 200 230, 200 200))\
        )",
    );
    let mp = to_multi(&district);
    let prepared = PreparedGeometry::from(district.clone());
    let index = IntervalTreeMultiPolygon::new(&mp);

    let tracks = [
        // Exactly along the shell's bottom edge.
        "LINESTRING(0 0, 50 0, 100 0)",
        // Along the lake hole's edge (same-orientation ring).
        "LINESTRING(40 40, 40 60, 60 60)",
        // Starts and ends on shell vertices.
        "LINESTRING(0 0, 50 50, 100 100)",
        // Closed track around the solid ring.
        "LINESTRING(10 10, 90 10, 90 90, 10 90, 10 10)",
        // Closed track around the lake (crosses nothing).
        "LINESTRING(35 35, 65 35, 65 65, 35 65, 35 35)",
        // Single-point tracks at representative positions.
        "POINT(50 50)",   // lake water, outside the island
        "POINT(50 50)",   // (duplicate harmless)
        "POINT(50 0)",    // on shell edge midpoint
        "POINT(0 0)",     // shell vertex
        "POINT(40 40)",   // lake hole vertex
        "POINT(50 50)",   // island interior
        "POINT(215 215)", // exclave interior
        "POINT(200 215)", // exclave edge
        "POINT(150 150)", // gap
    ];

    for (ti, wkt) in tracks.iter().enumerate() {
        let track = geom(wkt);

        let m1 = track.relate(&prepared);
        let m2 = track.relate(&district);
        assert_eq!(m1, m2, "track {ti} ({wkt}): track.relate(prepared) vs raw");

        let m3 = prepared.relate(&track);
        let m4 = district.relate(&track);
        assert_eq!(m3, m4, "track {ti} ({wkt}): prepared.relate(track) vs raw");
    }

    // Point probes: exact vertices/edges and near-boundary offsets.
    let probes: Vec<(f64, f64)> = vec![
        (0.0, 0.0),
        (100.0, 0.0),
        (100.0, 100.0),
        (0.0, 100.0), // shell vertices
        (50.0, 0.0),
        (0.0, 50.0),
        (100.0, 50.0),
        (50.0, 100.0), // shell edge midpoints
        (40.0, 40.0),
        (40.0, 60.0),
        (60.0, 60.0),
        (60.0, 40.0), // hole vertices
        (40.0, 50.0),
        (50.0, 40.0),
        (60.0, 50.0),
        (50.0, 60.0), // hole edge midpoints
        (45.0, 50.0),
        (50.0, 45.0),
        (55.0, 50.0),
        (50.0, 55.0),               // island edges
        (50.0, 50.0),               // island interior
        (35.0, 50.0),               // lake water
        (10.0, 50.0),               // solid
        (215.0, 215.0),             // exclave interior
        (200.0, 215.0),             // exclave edge
        (200.0, 200.0),             // exclave vertex
        (150.0, 150.0),             // gap
        (50.0 + 1e-9, 50.0 - 1e-9), // near island center (still island interior)
        (40.0 + 1e-9, 50.0),        // just inside the hole edge (lake side)
        (40.0 - 1e-9, 50.0),        // just outside the hole edge (solid side)
        (0.0 + 1e-9, 50.0),         // just inside shell
        (-1e-9, 50.0),              // just outside shell
    ];

    for (x, y) in probes {
        let p = geo::Point::new(x, y);
        assert_eq!(
            index.contains(&p),
            mp.contains(&p),
            "contains mismatch at ({x},{y})"
        );
        assert_eq!(
            index.intersects(&p),
            mp.intersects(&p),
            "intersects mismatch at ({x},{y})"
        );
    }
}
