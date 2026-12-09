//! Ramer–Douglas–Peucker line simplification.
//!
//! The original implementation in this crate was a recursive port of the
//! `simplify` module of the [`geo`](https://crates.io/crates/geo) crate (0.33.1).
//! It materialised a `Vec<RdpIndex>` (an index plus a `Coord` per point, 24 bytes
//! per input point) and every recursion level allocated and merged result vectors.
//! That was harmless for smooth tracks, but on step/state channels (relays, gears,
//! counters) the recursion degenerates and the allocation/merge churn dominated.
//!
//! The engines in this module keep the exact same RDP decision rule as the port:
//! the Euclidean point-to-segment distance used by `geo`'s `Euclidean` metric,
//! the right-most-farthest tie break (`distance >= best`) and the strict
//! `farthest_distance > epsilon` split test.  They differ only in execution
//! strategy:
//!
//! * [`rdp_indices`] runs an explicit-stack, one-byte keep-marker RDP directly over
//!   the caller's coordinate buffer.  For continuous input this returns the same
//!   retained indices (and therefore the same coordinates) as the recursive
//!   implementation, while using O(n) bytes of marker storage instead of a
//!   24-byte-per-point index vector and without recursive result merging.
//! * For step/state-like input (long runs of identical second coordinates, i.e.
//!   switch / gear / counter channels and axis-aligned raster contours), a
//!   run-endpoint skeleton is built first and RDP is run on that small skeleton.
//!   Indices are mapped back to the original coordinates.  This path is only
//!   used for inputs whose simplified output is allowed to differ; its result is
//!   verified against the tolerance contract and falls back to the exact engine.

use std::cell::Cell;

use geo::{Coord, Distance, Euclidean, Line};

/// Minimum number of points before the state-channel fast path is considered.
const STATE_MIN_POINTS: usize = 1024;

/// Maximum fraction of adjacent pairs whose second coordinate changes for a
/// polyline to be classified as step/state-like (average constant run length
/// of at least four samples).  Smooth tracks and analog signals have a change
/// at (almost) every sample and therefore stay on the exact engine.
const STATE_MAX_CHANGE_RATIO: f64 = 0.25;

/// Random access to an interleaved `(x, y)` coordinate sequence of `len_points`.
///
/// Implementations are cheap to clone/copy references and the hot loops are
/// monomorphised by the generic engines below so accessor calls inline.
pub trait CoordSource {
    /// Number of coordinate pairs.
    fn len_points(&self) -> usize;

    /// X coordinate of point `i`.
    fn x(&self, i: usize) -> f64;

    /// Y coordinate of point `i`.
    fn y(&self, i: usize) -> f64;
}

/// Zero-copy view over a contiguous interleaved `f64` buffer exported by PyO3
/// (for example a C-contiguous `float64` NumPy array).  `Cell` mirrors the
/// `&[Cell<f64>]` slice returned by [`pyo3::buffer::PyBuffer::as_slice`].
pub struct FlatCells<'a>(pub &'a [Cell<f64>]);

impl<'a> CoordSource for FlatCells<'a> {
    #[inline]
    fn len_points(&self) -> usize {
        self.0.len() / 2
    }

    #[inline]
    fn x(&self, i: usize) -> f64 {
        self.0[2 * i].get()
    }

    #[inline]
    fn y(&self, i: usize) -> f64 {
        self.0[2 * i + 1].get()
    }
}

/// Borrowed contiguous interleaved `f64` data (copied buffers and converted
/// dtypes), laid out as `[x0, y0, x1, y1, ...]`.
pub struct FlatF64<'a>(pub &'a [f64]);

impl<'a> CoordSource for FlatF64<'a> {
    #[inline]
    fn len_points(&self) -> usize {
        self.0.len() / 2
    }

    #[inline]
    fn x(&self, i: usize) -> f64 {
        self.0[2 * i]
    }

    #[inline]
    fn y(&self, i: usize) -> f64 {
        self.0[2 * i + 1]
    }
}

/// A sequence of `[x, y]` pairs, used for Python list/tuple input and for the
/// internally built run skeleton.
pub struct Pairs<'a>(pub &'a [[f64; 2]]);

impl<'a> CoordSource for Pairs<'a> {
    #[inline]
    fn len_points(&self) -> usize {
        self.0.len()
    }

    #[inline]
    fn x(&self, i: usize) -> f64 {
        self.0[i][0]
    }

    #[inline]
    fn y(&self, i: usize) -> f64 {
        self.0[i][1]
    }
}

/// Euclidean distance from point `i` to the segment between `l` and `r`,
/// evaluated through the same `geo` metric call as the original RDP port so
/// that decisions are bit-for-bit comparable.
#[inline]
fn segment_distance<S: CoordSource>(src: &S, i: usize, l: usize, r: usize) -> f64 {
    let point = Coord {
        x: src.x(i),
        y: src.y(i),
    };
    let start = Coord {
        x: src.x(l),
        y: src.y(l),
    };
    let end = Coord {
        x: src.x(r),
        y: src.y(r),
    };
    Euclidean.distance(point, &Line::new(start, end))
}

/// Iterative marker-based RDP with the same decisions as the recursive port.
///
/// The retained endpoints of every split segment are marked in `keep`; the
/// returned indices are ascending.  All storage is O(n) bytes for the marker
/// plus an explicit segment stack (O(log n) for well-behaved tracks).
fn rdp_marker<S: CoordSource>(src: &S, epsilon: f64) -> Vec<usize> {
    let n = src.len_points();
    if n == 0 {
        return Vec::new();
    }
    if epsilon <= 0.0 || n <= 2 {
        return (0..n).collect();
    }

    let mut keep = vec![0u8; n];
    keep[0] = 1;
    keep[n - 1] = 1;

    // Segments still to process, as inclusive index ranges.
    let mut stack: Vec<(usize, usize)> = Vec::with_capacity(64);
    stack.push((0, n - 1));

    while let Some((l, r)) = stack.pop() {
        if r - l <= 1 {
            continue;
        }

        // Build the chord once per segment, exactly as the recursive port did.
        let chord = Line::new(
            Coord {
                x: src.x(l),
                y: src.y(l),
            },
            Coord {
                x: src.x(r),
                y: src.y(r),
            },
        );

        // Mirror the original fold's initial accumulator `(index = 0, distance = 0)`:
        // the first interior candidate replaces it whenever its distance is
        // non-negative, and equal maxima replace the incumbent, so the right-most
        // farthest point wins ties.
        let mut farthest = l;
        let mut farthest_distance = 0.0f64;
        for i in l + 1..r {
            let point = Coord {
                x: src.x(i),
                y: src.y(i),
            };
            let distance = Euclidean.distance(point, &chord);
            if distance >= farthest_distance {
                farthest_distance = distance;
                farthest = i;
            }
        }

        if farthest_distance > epsilon {
            keep[farthest] = 1;
            // Push the right child first so the left child is processed first;
            // processing order is irrelevant to the retained set.
            stack.push((farthest, r));
            stack.push((l, farthest));
        }
    }

    (0..n).filter(|&i| keep[i] == 1).collect()
}

/// Squared point-to-segment distance with the same projection clamping as the
/// `geo` Euclidean metric, but without the final square root.  Used by the
/// state-channel skeleton engine where the output is allowed to differ from the
/// exact RDP result; ordering and the `epsilon` threshold are preserved in
/// squared space.
#[inline]
fn squared_segment_distance<S: CoordSource>(src: &S, i: usize, l: usize, r: usize) -> f64 {
    let px = src.x(i);
    let py = src.y(i);
    let ax = src.x(l);
    let ay = src.y(l);
    let bx = src.x(r);
    let by = src.y(r);
    let dx = bx - ax;
    let dy = by - ay;
    let length_sq = dx * dx + dy * dy;
    if length_sq == 0.0 {
        let ex = px - ax;
        let ey = py - ay;
        return ex * ex + ey * ey;
    }
    let mut t = ((px - ax) * dx + (py - ay) * dy) / length_sq;
    if t <= 0.0 {
        t = 0.0;
    } else if t >= 1.0 {
        t = 1.0;
    }
    let qx = ax + t * dx;
    let qy = ay + t * dy;
    let ex = px - qx;
    let ey = py - qy;
    ex * ex + ey * ey
}

/// Marker RDP using squared distances (faster hot loop) for the run skeleton.
/// The decision rule and tie break are otherwise identical to [`rdp_marker`].
fn rdp_marker_squared<S: CoordSource>(src: &S, epsilon: f64) -> Vec<usize> {
    let n = src.len_points();
    if n == 0 {
        return Vec::new();
    }
    if epsilon <= 0.0 || n <= 2 {
        return (0..n).collect();
    }
    let epsilon_sq = epsilon * epsilon;

    let mut keep = vec![0u8; n];
    keep[0] = 1;
    keep[n - 1] = 1;
    let mut stack: Vec<(usize, usize)> = Vec::with_capacity(64);
    stack.push((0, n - 1));

    while let Some((l, r)) = stack.pop() {
        if r - l <= 1 {
            continue;
        }
        let mut farthest = l;
        let mut farthest_distance_sq = 0.0f64;
        for i in l + 1..r {
            let distance_sq = squared_segment_distance(src, i, l, r);
            if distance_sq >= farthest_distance_sq {
                farthest_distance_sq = distance_sq;
                farthest = i;
            }
        }
        if farthest_distance_sq > epsilon_sq {
            keep[farthest] = 1;
            stack.push((farthest, r));
            stack.push((l, farthest));
        }
    }

    (0..n).filter(|&i| keep[i] == 1).collect()
}

/// Fraction of adjacent samples whose second coordinate changes.  A step
/// channel spends long runs at one level, so this ratio is far below one.
/// Exact equality is intentional: state levels are stored as exact integer
/// values converted to `f64` and coordinates are never recomputed.
#[allow(clippy::float_cmp)]
fn y_change_ratio<S: CoordSource>(src: &S) -> f64 {
    let n = src.len_points();
    if n <= 1 {
        return 0.0;
    }
    let mut changes = 0usize;
    let mut previous = src.y(0);
    for i in 1..n {
        let current = src.y(i);
        if current != previous {
            changes += 1;
        }
        previous = current;
    }
    changes as f64 / n as f64
}

/// Build the run-endpoint skeleton for a step-like polyline.
///
/// Every maximal run of identical `y` values contributes its first and last
/// original index; consecutive runs meet at the two transition-adjacent
/// samples, which are both retained.  Points inside a run are collinear on a
/// horizontal segment, so discarding them before RDP cannot change the
/// tolerance guarantee for the run's interior points.
///
/// Returns the skeleton coordinates and, for each skeleton position, the
/// corresponding original index.
#[allow(clippy::float_cmp)]
fn build_skeleton<S: CoordSource>(src: &S) -> (Vec<[f64; 2]>, Vec<usize>) {
    let n = src.len_points();
    let mut map: Vec<usize> = Vec::with_capacity(n.min(4096));
    map.push(0);

    for i in 1..n {
        if src.y(i) != src.y(i - 1) {
            // The previous run ends at i - 1; make sure its endpoint is present.
            if *map.last().expect("map always starts with 0") != i - 1 {
                map.push(i - 1);
            }
            // The new run starts at i.
            map.push(i);
        }
    }
    if *map.last().expect("map always starts with 0") != n - 1 {
        map.push(n - 1);
    }

    let skeleton = map
        .iter()
        .map(|&i| [src.x(i), src.y(i)])
        .collect::<Vec<[f64; 2]>>();
    (skeleton, map)
}

/// Verify the RDP tolerance contract for a candidate index sequence: endpoints
/// are present, indices are strictly increasing and every deleted point lies
/// within `epsilon` of the segment joining its bracketing retained points.
fn verify_contract<S: CoordSource>(src: &S, indices: &[usize], epsilon: f64) -> bool {
    let n = src.len_points();
    if indices.is_empty() || indices[0] != 0 || indices.last() != Some(&(n - 1)) {
        return false;
    }
    for pair in indices.windows(2) {
        let (l, r) = (pair[0], pair[1]);
        if l >= r || r >= n {
            return false;
        }
        for i in l + 1..r {
            if segment_distance(src, i, l, r) > epsilon {
                return false;
            }
        }
    }
    true
}

/// Retained indices for `src` using RDP with the state-channel fast path where
/// applicable.
///
/// The returned indices are always strictly increasing and start/end at the
/// first/last input point.  For continuous input this is the exact decision
/// sequence of the original recursive implementation.  For step-like input the
/// run skeleton is simplified and mapped back; if verification ever fails
/// (e.g. unusual floating-point behaviour) the exact engine is used instead.
pub fn rdp_indices<S: CoordSource>(src: &S, epsilon: f64) -> Vec<usize> {
    let n = src.len_points();
    if n == 0 {
        return Vec::new();
    }
    if epsilon <= 0.0 || n <= 2 {
        return (0..n).collect();
    }

    if n >= STATE_MIN_POINTS && y_change_ratio(src) <= STATE_MAX_CHANGE_RATIO {
        let (skeleton, map) = build_skeleton(src);
        let skeleton_source = Pairs(&skeleton);

        // Fast squared-distance RDP on the small skeleton; the state path is
        // allowed to choose different points, only the contract matters.
        let kept = rdp_marker_squared(&skeleton_source, epsilon);
        let mut indices: Vec<usize> = kept
            .into_iter()
            .map(|skeleton_pos| map[skeleton_pos])
            .collect();
        indices.sort_unstable();
        if verify_contract(src, &indices, epsilon) {
            return indices;
        }

        // Numeric doubt: exact geo-distance RDP on the skeleton.
        let kept = rdp_marker(&skeleton_source, epsilon);
        let mut indices: Vec<usize> = kept
            .into_iter()
            .map(|skeleton_pos| map[skeleton_pos])
            .collect();
        indices.sort_unstable();
        if verify_contract(src, &indices, epsilon) {
            return indices;
        }
        // Fall back to the exact full-input engine.
    }

    rdp_marker(src, epsilon)
}

/// Gather the interleaved coordinates at `indices` (used for the coordinate
/// returning API so output coordinates are exactly the input values).
pub fn gather_coords<S: CoordSource>(src: &S, indices: &[usize]) -> Vec<f64> {
    let mut flat = Vec::with_capacity(indices.len() * 2);
    for &i in indices {
        flat.push(src.x(i));
        flat.push(src.y(i));
    }
    flat
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn fixed_example_matches_expected_indices() {
        let points = [
            [0.0, 0.0],
            [5.0, 4.0],
            [11.0, 5.5],
            [17.3, 3.2],
            [27.8, 0.1],
        ];
        let src = Pairs(&points);
        assert_eq!(rdp_indices(&src, 1.0), vec![0, 1, 2, 4]);
    }

    #[test]
    fn edge_cases() {
        let empty: [[f64; 2]; 0] = [];
        assert!(rdp_indices(&Pairs(&empty), 1.0).is_empty());
        assert_eq!(rdp_indices(&Pairs(&[[1.0, 2.0]]), 1.0), vec![0]);
        assert_eq!(
            rdp_indices(&Pairs(&[[1.0, 2.0], [3.0, 4.0]]), 1.0),
            vec![0, 1]
        );
        let points = [
            [0.0, 0.0],
            [5.0, 4.0],
            [11.0, 5.5],
            [17.3, 3.2],
            [27.8, 0.1],
        ];
        assert_eq!(
            rdp_indices(&Pairs(&points), 0.0),
            (0..5).collect::<Vec<_>>()
        );
        assert_eq!(
            rdp_indices(&Pairs(&points), -1.0),
            (0..5).collect::<Vec<_>>()
        );
    }

    #[test]
    fn step_channel_is_legal_and_within_count_bound() {
        // Binary relay-like channel: long constant runs, eps below the level jump.
        let n = 20_000;
        let mut points = Vec::with_capacity(n);
        let mut level = 0.0f64;
        let mut run_left = 0usize;
        let mut seed = 12345u64;
        for i in 0..n {
            if run_left == 0 {
                seed ^= seed << 13;
                seed ^= seed >> 7;
                seed ^= seed << 17;
                level = (seed & 1) as f64;
                run_left = 5 + (seed as usize % 55);
            }
            run_left -= 1;
            points.push([i as f64, level]);
        }
        let src = Pairs(&points);
        let idx = rdp_indices(&src, 0.5);
        assert!(verify_contract(&src, &idx, 0.5));
        // The fast skeleton path must not retain materially more points than RDP.
        let exact = rdp_marker(&src, 0.5);
        assert!(idx.len() <= exact.len() * 101 / 100 + 2);
    }
}
