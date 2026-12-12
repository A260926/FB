//! Operations on matrix
//!
//! Various internal operations

mod extendable_matrix;
pub use extendable_matrix::{EMatrix, EVector};

use crate::parameters::kernel::Kernel;
use nalgebra::{storage::Storage, DMatrix, DVector, Dyn, Matrix, ViewStorage, U1};

//-----------------------------------------------------------------------------
// ARBITRARY STORAGE TYPES

/// matrix with arbitrary storage
/// S: Storage<f64, Dyn, Dyn>
pub type SMatrix<S> = Matrix<f64, Dyn, Dyn, S>;

/// row vector with arbitrary storage
/// S: Storage<f64, U1, Dyn>
pub type SRowVector<S> = Matrix<f64, U1, Dyn, S>;

/// vector with arbitrary storage
/// S: Storage<f64, Dyn, U1>
pub type SVector<S> = Matrix<f64, Dyn, U1, S>;

//-----------------------------------------------------------------------------
// SLICE TYPES

/// represents a slice of a matrix
pub type MatrixSlice<'a> = Matrix<f64, Dyn, Dyn, ViewStorage<'a, f64, Dyn, Dyn, U1, Dyn>>;

/// represents a view to a column from a matrix
pub type VectorSlice<'a> = Matrix<f64, Dyn, U1, ViewStorage<'a, f64, Dyn, U1, U1, Dyn>>;

//-----------------------------------------------------------------------------
// CHOLESKY FACTOR

/// Cholesky decomposition of the covariance matrix, kept in a growable buffer.
///
/// This stores the lower-triangular factor `L` such that `L * L^T = K` (up to the
/// numerical protection described below). Unlike `nalgebra`'s `Cholesky`, the
/// underlying buffer has a capacity that grows geometrically, which makes it
/// possible to append a row in `O(n^2)` time and amortized `O(n^2)` memory without
/// reallocating the whole factor at every sample.
///
/// When a diagonal term would be non-positive (which happens for duplicated or
/// almost duplicated inputs in a noiseless model), the optional `substitute` value
/// is used in its place, exactly like `nalgebra::Cholesky::new_with_substitute`.
#[cfg_attr(feature = "friedrich_serde", derive(serde::Deserialize, serde::Serialize))]
pub struct CholeskyFactor
{
    /// Buffer containing the lower-triangular factor. Only the top-left `size * size`
    /// block is meaningful, the rest of the buffer is kept at zero.
    data: DMatrix<f64>,
    /// Number of rows / columns of the factor that are currently in use.
    size: usize,
    /// Value used in place of a non-positive diagonal term (numerical protection).
    substitute: Option<f64>
}

// The triangular solves and the Schur complement update are written with explicit
// indices to keep tight control over the numerical operations and the memory access
// pattern (the factor is stored column-major).
#[allow(clippy::needless_range_loop, clippy::manual_memcpy)]
impl CholeskyFactor
{
    /// Builds an empty factor that can hold up to `capacity` samples without reallocating.
    fn with_capacity(capacity: usize, substitute: Option<f64>) -> Self
    {
        let capacity = capacity.max(1);
        CholeskyFactor { data: DMatrix::zeros(capacity, capacity), size: 0, substitute }
    }

    /// Makes sure that the underlying buffer can hold at least `required` samples.
    fn ensure_capacity(&mut self, required: usize)
    {
        let capacity = self.data.nrows();
        if required <= capacity
        {
            return;
        }
        // Geometric growth (by a factor 1.5, like `EMatrix`) so that the total
        // reallocation cost stays linear in the final size and the cumulative amount
        // of memory requested stays bounded.
        let new_capacity = required.max(capacity + capacity / 2 + 1);
        let mut new_data = DMatrix::zeros(new_capacity, new_capacity);
        // Copies the meaningful top-left block (uses the same API as `EMatrix::add_rows`).
        new_data.index_mut((..self.size, ..self.size))
                .copy_from(&self.data.index((..self.size, ..self.size)));
        self.data = new_data;
    }

    /// Appends the next row/column to the factor.
    ///
    /// `covariances[i]` is the covariance between the new sample and the `i`-th
    /// previous sample, `diagonal` is the variance of the new sample (kernel
    /// variance plus noise variance).
    fn push_row(&mut self, covariances: &[f64], diagonal: f64)
    {
        let n = self.size;
        assert_eq!(covariances.len(), n, "CholeskyFactor::push_row: wrong number of covariances");
        self.ensure_capacity(n + 1);

        // Solves L * w = covariances using a column-oriented forward substitution.
        // The factor is stored in column-major order, so the inner loop walks memory
        // contiguously.
        let mut w = vec![0f64; n];
        let mut residual_vector = covariances.to_vec();
        for j in 0..n
        {
            let wj = residual_vector[j] / self.data[(j, j)];
            w[j] = wj;
            if wj != 0.
            {
                for i in (j + 1)..n
                {
                    residual_vector[i] -= self.data[(i, j)] * wj;
                }
            }
        }

        // Schur complement: the variance that is not already explained by the
        // previous samples.
        let mut residual = diagonal;
        for i in 0..n
        {
            residual -= w[i] * w[i];
        }

        // A residual that is non-positive, non-finite or below the floating point
        // noise floor of the diagonal means that the covariance matrix is not
        // strictly positive definite (duplicated or almost duplicated points in a
        // noiseless model). Using such a pivot would produce a numerically unstable
        // factor, so we use the numerical protection value when the user provided
        // one. Without a protection value we keep a positive residual as-is and
        // otherwise fail with an explicit message.
        let noise_floor = diagonal.abs() * f64::EPSILON * (n as f64 + 1.);
        let is_degenerate = !residual.is_finite() || residual <= noise_floor;
        let pivot = if !is_degenerate
        {
            residual
        }
        else if let Some(epsilon) = self.substitute
        {
            if epsilon.is_finite() && epsilon > 0.
            {
                epsilon
            }
            else
            {
                panic!("`cholesky_epsilon` should be strictly positive but we tried to use {epsilon}")
            }
        }
        else if residual.is_finite() && residual > 0.
        {
            // No protection value available: keep the (small but positive) pivot
            // rather than failing, the caller asked for an unprotected decomposition.
            residual
        }
        else
        {
            panic!("Cholesky decomposition failed, consider setting `cholesky_epsilon` via `GaussianProcessBuilder`")
        };

        for i in 0..n
        {
            self.data[(n, i)] = w[i];
        }
        self.data[(n, n)] = pivot.sqrt();
        self.size = n + 1;
    }

    /// Solves `L * x = b` for a single right-hand side.
    pub fn solve_lower_triangular_vector<S: Storage<f64, Dyn, U1>>(&self, b: &SVector<S>) -> DVector<f64>
    {
        let n = self.size;
        assert_eq!(b.nrows(), n);
        let mut x = DVector::zeros(n);
        for i in 0..n
        {
            let mut value = b[i];
            for j in 0..i
            {
                value -= self.data[(i, j)] * x[j];
            }
            x[i] = value / self.data[(i, i)];
        }
        x
    }

    /// Solves `L * X = B`, returning `L^-1 * B`.
    pub fn solve_lower_triangular<S: Storage<f64, Dyn, Dyn>>(&self, b: &SMatrix<S>) -> DMatrix<f64>
    {
        let n = self.size;
        assert_eq!(b.nrows(), n);
        let mut x = DMatrix::zeros(n, b.ncols());
        for column in 0..b.ncols()
        {
            for i in 0..n
            {
                let mut value = b[(i, column)];
                for j in 0..i
                {
                    value -= self.data[(i, j)] * x[(j, column)];
                }
                x[(i, column)] = value / self.data[(i, i)];
            }
        }
        x
    }

    /// Solves `K * X = B` where `K = L * L^T`.
    pub fn solve<S: Storage<f64, Dyn, Dyn>>(&self, b: &SMatrix<S>) -> DMatrix<f64>
    {
        let n = self.size;
        assert_eq!(b.nrows(), n);
        let mut x = DMatrix::zeros(n, b.ncols());
        for column in 0..b.ncols()
        {
            // Forward substitution: L * z = b.
            let mut z = vec![0f64; n];
            for i in 0..n
            {
                let mut value = b[(i, column)];
                for j in 0..i
                {
                    value -= self.data[(i, j)] * z[j];
                }
                z[i] = value / self.data[(i, i)];
            }
            // Backward substitution: L^T * x = z.
            for i in (0..n).rev()
            {
                let mut value = z[i];
                for j in (i + 1)..n
                {
                    value -= self.data[(j, i)] * x[(j, column)];
                }
                x[(i, column)] = value / self.data[(i, i)];
            }
        }
        x
    }

    /// Returns the inverse of the covariance matrix.
    pub fn inverse(&self) -> DMatrix<f64>
    {
        self.solve(&DMatrix::identity(self.size, self.size))
    }

    /// Logarithm of the determinant of the covariance matrix.
    pub fn log_determinant(&self) -> f64
    {
        2. * (0..self.size).map(|i| self.data[(i, i)].ln()).sum::<f64>()
    }
}

//-----------------------------------------------------------------------------
// COVARIANCE MATRIX

/// computes a covariance matrix using a given kernel and two matrices
/// the output has one row per row in m1 and one column per row in m2
pub fn make_covariance_matrix<S1: Storage<f64, Dyn, Dyn>, S2: Storage<f64, Dyn, Dyn>, K: Kernel>(
    m1: &SMatrix<S1>,
    m2: &SMatrix<S2>,
    kernel: &K)
    -> DMatrix<f64>
{
    DMatrix::<f64>::from_fn(m1.nrows(), m2.nrows(), |r, c| {
        let x = m1.row(r);
        let y = m2.row(c);
        kernel.kernel(&x, &y)
    })
}

/// Computes the cholesky decomposition of the covariance matrix of some inputs.
/// Adds a given diagonal noise.
/// Relies on the fact that only the lower triangular part of the matrix is needed for the decomposition.
pub fn make_cholesky_cov_matrix<S: Storage<f64, Dyn, Dyn>, K: Kernel>(inputs: &SMatrix<S>,
                                                                      kernel: &K,
                                                                      diagonal_noise: f64,
                                                                      cholesky_epsilon: Option<f64>)
                                                                      -> CholeskyFactor
{
    let nb_inputs = inputs.nrows();
    let mut covmat_cholesky = CholeskyFactor::with_capacity(nb_inputs, cholesky_epsilon);

    // Adds the samples one row at a time. This is the exact same code path as the
    // incremental update, so that both ways of building the model agree numerically.
    for (row_index, row) in inputs.row_iter().enumerate()
    {
        let covariances: Vec<f64> =
            inputs.row_iter().take(row_index).map(|previous| kernel.kernel(&previous, &row)).collect();
        // Adds diagonal noise.
        let diagonal = kernel.kernel(&row, &row) + diagonal_noise * diagonal_noise;
        covmat_cholesky.push_row(&covariances, diagonal);
    }

    covmat_cholesky
}

/// Add rows to the covariance matrix by updating its Cholesky decomposition in place.
/// This is a O(n²*c) operation where n is the number of rows of the covariance matrix and c the number of new rows.
/// `all_inputs` is a matrix with one row per input, the `nb_new_inputs` last rows are the one we want to add.
pub fn add_rows_cholesky_cov_matrix<S: Storage<f64, Dyn, Dyn>, K: Kernel>(covmat_cholesky: &mut CholeskyFactor,
                                                                          all_inputs: &SMatrix<S>,
                                                                          nb_new_inputs: usize,
                                                                          kernel: &K,
                                                                          diagonal_noise: f64)
{
    // Extracts the number of old inputs from full inputs.
    let nb_old_inputs = all_inputs.nrows() - nb_new_inputs;

    for row_index in 0..nb_new_inputs
    {
        let index = nb_old_inputs + row_index;
        let row = all_inputs.row(index);

        // Computes the covariances between the new sample and all the previous ones.
        let covariances: Vec<f64> =
            (0..index).map(|previous_index| kernel.kernel(&all_inputs.row(previous_index), &row)).collect();
        // Adds diagonal noise.
        let diagonal = kernel.kernel(&row, &row) + diagonal_noise * diagonal_noise;

        // Appends the row to the cholesky decomposition with an O(n²) operation.
        covmat_cholesky.push_row(&covariances, diagonal);
    }
}

/// Returns a vector with the gradient of the covariance matrix (which is a matrix) for each kernel parameter.
pub fn make_gradient_covariance_matrices<S: Storage<f64, Dyn, Dyn>, K: Kernel>(inputs: &SMatrix<S>,
                                                                               kernel: &K)
                                                                               -> Vec<DMatrix<f64>>
{
    // Empty covariance matrices.
    let mut covmatrices: Vec<_> =
        (0..kernel.nb_parameters()).map(|_| {
                                       DMatrix::<f64>::from_element(inputs.nrows(), inputs.nrows(), f64::NAN)
                                   })
                                   .collect();

    // Computes the covariance for all the lower triangular matrix.
    for (col_index, x) in inputs.row_iter().enumerate()
    {
        for (row_index, y) in inputs.row_iter().enumerate().skip(col_index)
        {
            for (&grad, mat) in kernel.gradient(&x, &y).iter().zip(covmatrices.iter_mut())
            {
                mat[(row_index, col_index)] = grad;
                mat[(col_index, row_index)] = grad;
            }
        }
    }

    covmatrices
}
