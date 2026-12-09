//! Python bindings for the line simplification algorithms in the [`geo`](https://crates.io/crates/geo) crate.

mod rdp;

use geo::{Coord, LineString, SimplifyVw, SimplifyVwIdx, SimplifyVwPreserve};
use numpy::ndarray::Array2;
use numpy::{IntoPyArray, PyUntypedArray};
use pyo3::buffer::PyBuffer;
use pyo3::exceptions::PyValueError;
use pyo3::prelude::*;

/// Copy `coords` into a `LineString`.
///
/// Any object exposing a float64 buffer (e.g. a NumPy array, contiguous or not) is read directly,
/// and must have shape `(N, 2)`. NumPy arrays of other dtypes are converted to float64 first.
/// Anything else must be a sequence of `(x, y)` pairs.
fn extract_coords(coords: &Bound<'_, PyAny>) -> PyResult<LineString<f64>> {
    let buf = match PyBuffer::<f64>::get(coords) {
        Ok(buf) => Some(buf),
        Err(_) if coords.is_instance_of::<PyUntypedArray>() => Some(PyBuffer::get(
            &coords.call_method1("astype", ("float64",))?,
        )?),
        Err(_) => None,
    };
    if let Some(buf) = buf {
        if !matches!(buf.shape(), [_, 2]) {
            return Err(PyValueError::new_err(format!(
                "coordinates must have shape (N, 2), got {:?}",
                buf.shape()
            )));
        }
        // Read C-contiguous buffers in place, and copy anything else into C order first
        let py = coords.py();
        return Ok(match buf.as_slice(py) {
            Some(cells) => cells
                .chunks_exact(2)
                .map(|c| Coord {
                    x: c[0].get(),
                    y: c[1].get(),
                })
                .collect(),
            None => buf
                .to_vec(py)?
                .chunks_exact(2)
                .map(|c| Coord { x: c[0], y: c[1] })
                .collect(),
        });
    }
    let pairs: Vec<[f64; 2]> = coords.extract().map_err(|e| {
        let err = PyValueError::new_err("coordinates must be a sequence of (x, y) number pairs");
        err.set_cause(coords.py(), Some(e));
        err
    })?;
    Ok(pairs.into_iter().map(|[x, y]| Coord { x, y }).collect())
}

/// A simplified LineString, or the indices of its retained coordinates
enum Simplified {
    Coords(LineString<f64>),
    Indices(Vec<usize>),
}

/// Simplify `coords` using `algorithm`, without holding the GIL.
///
/// Empty input is returned unaltered. NumPy array input produces NumPy array output, and
/// anything else produces lists.
fn simplify<'py>(
    coords: &Bound<'py, PyAny>,
    epsilon: f64,
    algorithm: fn(&LineString<f64>, f64) -> Simplified,
) -> PyResult<Bound<'py, PyAny>> {
    if coords.len()? == 0 {
        return Ok(coords.clone());
    }
    let py = coords.py();
    let ls = extract_coords(coords)?;
    let simplified = py.detach(|| algorithm(&ls, epsilon));
    let as_array = coords.is_instance_of::<PyUntypedArray>();
    match simplified {
        Simplified::Coords(ls) if as_array => {
            let flat: Vec<f64> = ls.0.iter().flat_map(|c| [c.x, c.y]).collect();
            let arr = Array2::from_shape_vec((ls.0.len(), 2), flat)
                .expect("a LineString flattens to (N, 2)");
            Ok(arr.into_pyarray(py).into_any())
        }
        Simplified::Coords(ls) => {
            let pairs: Vec<[f64; 2]> = ls.0.iter().map(|c| [c.x, c.y]).collect();
            pairs.into_pyobject(py)
        }
        Simplified::Indices(idx) if as_array => Ok(idx.into_pyarray(py).into_any()),
        Simplified::Indices(idx) => idx.into_pyobject(py),
    }
}

/// Run the tuned RDP engine on `coords`.
///
/// Returns the retained original indices and, when `want_coords` is set, the
/// interleaved retained `(x, y)` values gathered from the same source.
///
/// Float64 buffers are read directly: C-contiguous buffers are consumed
/// zero-copy through their `Cell` slice, and anything else is copied into a
/// flat `Vec<f64>` exactly as the former `extract_coords` path did.  NumPy
/// arrays of other dtypes are converted to float64 first.  Everything else is
/// extracted as a sequence of `[x, y]` pairs.  The CPU-bound simplification
/// runs without the GIL.
fn run_rdp(
    coords: &Bound<'_, PyAny>,
    epsilon: f64,
    want_coords: bool,
) -> PyResult<(Vec<usize>, Vec<f64>)> {
    let py = coords.py();

    // Objects exposing a float64 buffer (NumPy float64 arrays and friends).
    if let Ok(buf) = PyBuffer::<f64>::get(coords) {
        if !matches!(buf.shape(), [_, 2]) {
            return Err(PyValueError::new_err(format!(
                "coordinates must have shape (N, 2), got {:?}",
                buf.shape()
            )));
        }
        if let Some(cells) = buf.as_slice(py) {
            let source = rdp::FlatCells(cells);
            let indices = py.detach(|| rdp::rdp_indices(&source, epsilon));
            let flat = if want_coords {
                rdp::gather_coords(&source, &indices)
            } else {
                Vec::new()
            };
            return Ok((indices, flat));
        }
        let flat_buffer = buf.to_vec(py)?;
        let source = rdp::FlatF64(&flat_buffer);
        let indices = py.detach(|| rdp::rdp_indices(&source, epsilon));
        let flat = if want_coords {
            rdp::gather_coords(&source, &indices)
        } else {
            Vec::new()
        };
        return Ok((indices, flat));
    }

    // NumPy arrays of other dtypes: convert to float64, then read the buffer.
    if coords.is_instance_of::<PyUntypedArray>() {
        let converted = coords.call_method1("astype", ("float64",))?;
        let buf = PyBuffer::<f64>::get(&converted)?;
        if !matches!(buf.shape(), [_, 2]) {
            return Err(PyValueError::new_err(format!(
                "coordinates must have shape (N, 2), got {:?}",
                buf.shape()
            )));
        }
        if let Some(cells) = buf.as_slice(py) {
            let source = rdp::FlatCells(cells);
            let indices = py.detach(|| rdp::rdp_indices(&source, epsilon));
            let flat = if want_coords {
                rdp::gather_coords(&source, &indices)
            } else {
                Vec::new()
            };
            return Ok((indices, flat));
        }
        let flat_buffer = buf.to_vec(py)?;
        let source = rdp::FlatF64(&flat_buffer);
        let indices = py.detach(|| rdp::rdp_indices(&source, epsilon));
        let flat = if want_coords {
            rdp::gather_coords(&source, &indices)
        } else {
            Vec::new()
        };
        return Ok((indices, flat));
    }

    // Anything else must be a sequence of (x, y) number pairs.
    let pairs: Vec<[f64; 2]> = coords.extract().map_err(|e| {
        let err = PyValueError::new_err("coordinates must be a sequence of (x, y) number pairs");
        err.set_cause(coords.py(), Some(e));
        err
    })?;
    let source = rdp::Pairs(&pairs);
    let indices = py.detach(|| rdp::rdp_indices(&source, epsilon));
    let flat = if want_coords {
        rdp::gather_coords(&source, &indices)
    } else {
        Vec::new()
    };
    Ok((indices, flat))
}

/// Simplify `coords` using the Ramer-Douglas-Peucker algorithm.
/// Input: a list of lat, lon coordinates, and an epsilon float (Try 1.0 to begin with, reducing by orders of magnitude)
/// Output: a simplified list of coordinates
///
/// Example: simplify_coords([
///     [0.0, 0.0], [5.0, 4.0], [11.0, 5.5], [17.3, 3.2], [27.8, 0.1]],
///     1.0)
/// Result: [[0.0, 0.0], [5.0, 4.0], [11.0, 5.5], [27.8, 0.1]]
#[pyfunction]
fn simplify_coords<'py>(coords: &Bound<'py, PyAny>, epsilon: f64) -> PyResult<Bound<'py, PyAny>> {
    if coords.len()? == 0 {
        return Ok(coords.clone());
    }
    let py = coords.py();
    let as_array = coords.is_instance_of::<PyUntypedArray>();
    let (indices, flat) = run_rdp(coords, epsilon, true)?;
    if as_array {
        let arr = Array2::from_shape_vec((indices.len(), 2), flat)
            .expect("a gathered coordinate sequence has shape (N, 2)");
        Ok(arr.into_pyarray(py).into_any())
    } else {
        let pairs: Vec<[f64; 2]> = flat.chunks_exact(2).map(|c| [c[0], c[1]]).collect();
        Ok(pairs.into_pyobject(py))
    }
}

/// Simplify a LineString using the Ramer-Douglas-Peucker algorithm.
/// Input: a list of lat, lon coordinates, and an epsilon float (Try 1.0 to begin with, reducing by orders of magnitude)
/// Output: a simplified list of coordinate indices
///
/// Example: simplify_coords_idx([
///     [0.0, 0.0], [5.0, 4.0], [11.0, 5.5], [17.3, 3.2], [27.8, 0.1]],
///     1.0)
/// Result: [0, 1, 2, 4]
#[pyfunction]
fn simplify_coords_idx<'py>(
    coords: &Bound<'py, PyAny>,
    epsilon: f64,
) -> PyResult<Bound<'py, PyAny>> {
    if coords.len()? == 0 {
        return Ok(coords.clone());
    }
    let py = coords.py();
    let as_array = coords.is_instance_of::<PyUntypedArray>();
    let (indices, _) = run_rdp(coords, epsilon, false)?;
    if as_array {
        Ok(indices.into_pyarray(py).into_any())
    } else {
        Ok(indices.into_pyobject(py))
    }
}

/// Simplify a LineString using the Visvalingam-Whyatt algorithm.
/// Input: a list of lat, lon coordinates, and an epsilon float
/// Output: a simplified list of coordinates
///
/// Example: simplify_coords_vw([
///     [5.0, 2.0], [3.0, 8.0], [6.0, 20.0], [7.0, 25.0], [10.0, 10.0]],
///     30.0)
/// Result: [[5.0, 2.0], [7.0, 25.0], [10.0, 10.0]]
#[pyfunction]
fn simplify_coords_vw<'py>(
    coords: &Bound<'py, PyAny>,
    epsilon: f64,
) -> PyResult<Bound<'py, PyAny>> {
    simplify(coords, epsilon, |ls, e| {
        Simplified::Coords(ls.simplify_vw(e))
    })
}

/// Simplify a LineString using the Visvalingam-Whyatt algorithm.
/// Input: a list of lat, lon coordinates, and an epsilon float
/// Output: a simplified list of coordinate indices
///
/// Example: simplify_coords_vw_idx([
///     [5.0, 2.0], [3.0, 8.0], [6.0, 20.0], [7.0, 25.0], [10.0, 10.0]],
///     30.0)
/// Result: [0, 3, 4]
#[pyfunction]
fn simplify_coords_vw_idx<'py>(
    coords: &Bound<'py, PyAny>,
    epsilon: f64,
) -> PyResult<Bound<'py, PyAny>> {
    simplify(coords, epsilon, |ls, e| {
        Simplified::Indices(ls.simplify_vw_idx(e))
    })
}

/// Simplify a LineString using a topology-preserving variant of the
/// Visvalingam-Whyatt algorithm.
/// Input: a list of lat, lon coordinates, and an epsilon float
/// Output: a simplified list of coordinates
///
/// Example: simplify_coords_vwp([
///     [5.0, 2.0], [3.0, 8.0], [6.0, 20.0], [7.0, 25.0], [10.0, 10.0]],
///     30.0)
/// Result: [[5.0, 2.0], [7.0, 25.0], [10.0, 10.0]]
#[pyfunction]
fn simplify_coords_vwp<'py>(
    coords: &Bound<'py, PyAny>,
    epsilon: f64,
) -> PyResult<Bound<'py, PyAny>> {
    simplify(coords, epsilon, |ls, e| {
        Simplified::Coords(ls.simplify_vw_preserve(e))
    })
}

#[pymodule(gil_used = false)]
mod cutil {
    #[pymodule_export]
    use super::{
        simplify_coords, simplify_coords_idx, simplify_coords_vw, simplify_coords_vw_idx,
        simplify_coords_vwp,
    };
}
