#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
Module for the FFTKDE.
"""

import numbers
from typing import Callable, Optional, Union
import warnings

import numpy as np
from scipy.signal import convolve

from KDEpy.BaseKDE import BaseKDE
from KDEpy.binning import linear_binning, linbin_1d_chunked, equidistant_dx
from KDEpy.utils import cartesian

# The compiled binning helpers (the extension is required by the package).
# Accessing the module (instead of importing individual names) lets the 1D
# path fall back to the pure-NumPy chunked binning when a newer helper is
# absent from a pre-built extension.
from KDEpy import _cutils


class FFTKDE(BaseKDE):
    r"""
    This class implements a convolution (FFT) based computation of a KDE.
    While this implementation is very fast, there are some limitations: (1) the
    bandwidth must be constant, (2) the KDE must be evaluated on an
    equidistant grid and (3) the grid must encompass every data point.
    The finer the grid, the smaller the error.

    The evaluation step is split into two phases. First the :math:`N` data
    points are binned using a linear binning routine on an equidistant grid `x`
    with :math:`n` grid points. This runs in :math:`O(N 2^d)` time.
    Then the kernel is evaluated once on :math:`\leq n` points and the result
    of the kernel evaluation and the binned data is convolved. Using the
    convolution theorem, this step runs in :math:`O(n \log n)` time.
    While :math:`N` may be millions, :math:`n` is typically 2**10. The total
    running time of the algorithm is :math:`O(N 2^d + n \log n)`.
    See references for more information.

    The implementation is reminiscent of the one found in statsmodels. However,
    unlike the statsmodels implementation every kernel is available for FFT
    computation, weighted data is available for FFT computation, and no large
    temporary arrays are created.

    Parameters
    ----------
    kernel : str or callable
        Kernel function, or string matching available options. See cls._available_kernels.keys() for choices.
    bw : float or str
        Bandwidth or bandwidth selection method. If a float is passed, it
        is the standard deviation of the kernel. If a string it passed, it
        is the bandwidth selection method, see cls._bw_methods.keys() for
        choices.

    Examples
    --------
    >>> data = np.random.randn(2**10)
    >>> # (1) Automatic bw selection using Improved Sheather Jones (ISJ)
    >>> x, y = FFTKDE(bw='ISJ').fit(data).evaluate()
    >>> # (2) Explicit choice of kernel and bw (standard deviation of kernel)
    >>> x, y = FFTKDE(kernel='triweight', bw=0.5).fit(data).evaluate()
    >>> weights = data + 10
    >>> # (3) Using a grid and weights for the data
    >>> y = FFTKDE(kernel='epa', bw=0.5).fit(data, weights).evaluate(x)
    >>> # (4) If you supply your own grid, it must be equidistant
    >>> y = FFTKDE().fit(data)(np.linspace(-10, 10, num=2**12))

    References
    ----------
    - Wand, M. P., and M. C. Jones. Kernel Smoothing.
      London ; New York: Chapman and Hall/CRC, 1995. Pages 182-192.
    - Statsmodels implementation, at
      ``statsmodels.nonparametric.kde.KDEUnivariate``.

    """

    def __init__(self, kernel: Union[str, Callable] = "gaussian", bw: Union[float, str] = 1, norm: int = 2):
        self.norm = norm
        super().__init__(kernel, bw)
        assert isinstance(self.norm, numbers.Number) and self.norm > 0

    def fit(self, data: np.ndarray, weights: Optional[np.ndarray] = None) -> "FFTKDE":
        """
        Fit the KDE to the data. This validates the data and stores it.
        Computations are performed upon evaluation on a specific grid.

        Parameters
        ----------
        data: array-like
            The data points.
        weights: array-like
            One weight per data point. Must have same shape as the data.

        Returns
        -------
        self
            Returns the instance.

        Examples
        --------
        >>> data = [1, 3, 4, 7]
        >>> weights = [3, 4, 2, 1]
        >>> kde = FFTKDE().fit(data, weights=None)
        >>> kde = FFTKDE().fit(data, weights=weights)
        >>> x, y = kde.evaluate()
        """

        # Sets self.data
        super().fit(data, weights)
        return self

    def evaluate(self, grid_points: Optional[Union[np.ndarray, int, tuple]] = None) -> Union[np.ndarray, tuple]:
        """
        Evaluate on equidistant grid points.

        Parameters
        ----------
        grid_points: array-like, int, tuple or None
            A grid (mesh) to evaluate on. High dimensional grids must have
            shape (obs, dims). If an integer is passed, it's the number of grid
            points on an equidistant grid. If a tuple is passed, it's the
            number of grid points in each dimension. If None, a grid will be
            automatically created.

        Returns
        -------
        y: array-like
            If a grid is supplied, `y` is returned. If no grid is supplied,
            a tuple (`x`, `y`) is returned.

        Examples
        --------
        >>> kde = FFTKDE().fit([1, 3, 4, 7])
        >>> # Three ways to evaluate a fitted KDE object:
        >>> x, y = kde.evaluate()  # (1) Auto grid
        >>> x, y = kde.evaluate(256)  # (2) Auto grid with 256 points
        >>> # (3) Use a custom grid (make sure it's wider than the data)
        >>> x_grid = np.linspace(-10, 25, num=2**10)  # <- Must be equidistant
        >>> y = kde.evaluate(x_grid)  # Notice that only y is returned
        """

        # This method sets self.grid_points and verifies it
        super().evaluate(grid_points)

        # Extra verification for FFTKDE (checking the sorting property)
        if not _cutils.grid_is_sorted(self.grid_points):
            raise ValueError("The grid must be sorted.")

        if isinstance(self.bw, numbers.Number) and self.bw > 0:
            bw = float(self.bw)
        else:
            raise ValueError("The bw must be a number.")
        self.bw = bw

        # The 1D path is implemented with scale/offset-invariant grid-index
        # arithmetic and O(n_grid) working memory. Higher-dimensional grids
        # keep the original cartesian-grid convolution path.
        if self.grid_points.shape[1] == 1:
            ans = self._evaluate_1d(bw)
        else:
            ans = self._evaluate_nd(bw)

        return self._evalate_return_logic(ans, self.grid_points)

    def _kernel_half_width_cells(self, bw: float, dx: float, n_grid: int) -> int:
        """Number of grid cells the kernel spans on each side (``L``).

        The physical support radius is converted to grid cells and capped at
        ``n_grid - 1``, the largest offset between two grid nodes.
        """
        if self.kernel.finite_support:
            real_bw = float(self.kernel.support) * bw
        else:
            # BaseKDE stores the practical support used to build an automatic
            # grid; for a user-supplied grid compute it here.
            real_bw = getattr(self, "_kernel_practical_support", None)
            if real_bw is None:
                real_bw = self.kernel.practical_support(bw)
            real_bw = float(real_bw)

        L = int(np.floor(real_bw / dx))
        return max(0, min(L, n_grid - 1))

    def _convolve_1d(self, binned: np.ndarray, dx: float, bw: float) -> np.ndarray:
        """Convolve the binned grid masses with the sampled 1D kernel.

        The kernel is sampled at offsets ``q * dx`` for ``q = -L, ..., L``
        (the center sample is exactly at offset zero). Kernel evaluation is
        chunked and offset coordinates are generated per chunk so the peak
        temporary allocation stays ``O(chunk + n_grid)``.

        The centered ``same`` convolution returns exactly ``n_grid`` points
        (scipy's ``same`` output follows the first input) and implements

            y[i] = sum_j binned[j] * K((i - j) * dx).

        The direct convolution engine is requested explicitly: it is fast for
        the grid sizes used here and avoids the large FFT work buffers that
        would otherwise dominate the memory budget after the O(N) binning
        temporaries are removed.
        """
        n_grid = binned.shape[0]
        L = self._kernel_half_width_cells(bw, dx, n_grid)
        m = 2 * L + 1

        kernel_weights = np.empty(m, dtype=np.float64)
        # Small chunks keep the temporaries inside Kernel.evaluate bounded;
        # the number of calls is still negligible for grid sizes ~ 1e4.
        chunk = 256
        for start in range(0, m, chunk):
            stop = min(start + chunk, m)
            # Offsets for tap indices [start, stop); tap index ``t`` has
            # q = t - L, so q ranges over [-L + start, -L + stop).
            q = np.arange(-L + start, -L + stop, dtype=np.float64)
            offsets = dx * q
            kw = np.asarray(
                self.kernel(offsets, bw=bw, norm=self.norm), dtype=np.float64
            ).reshape(-1)
            kernel_weights[start:stop] = kw

        try:
            return convolve(binned, kernel_weights, mode="same", method="direct")
        except TypeError:
            # Older SciPy without the ``method`` keyword.
            return convolve(binned, kernel_weights, mode="same")

    def _evaluate_1d(self, bw: float) -> np.ndarray:
        """Memory-light, scale-invariant 1D FFTKDE evaluation."""
        grid = np.asarray(self.grid_points[:, 0], dtype=np.float64)
        n_grid = grid.shape[0]
        g0 = float(grid[0])
        g1 = float(grid[-1])
        # Scale-aware equidistance check; also yields the nominal spacing.
        dx = equidistant_dx(grid)
        inv_dx = 1.0 / dx

        data = np.asarray(self.data[:, 0], dtype=np.float64)

        # Step 0 - Every data point must lie strictly inside the grid.
        if not (g0 < float(data.min()) and g1 > float(data.max())):
            raise ValueError("Every data point must be inside of the grid.")

        # Step 1 - Linear binning in grid-index coordinates. The Cython direct
        # routines transform each point in-loop (no O(n_obs) transformed or
        # renormalized arrays). A chunked NumPy routine is the fallback when
        # the compiled extension predates these helpers.
        bin_buffer = np.zeros(n_grid + 1, dtype=np.float64)
        weights = self.weights

        if weights is None:
            direct = getattr(_cutils, "linbin_1d_direct", None)
            if direct is not None:
                direct(data, g0, inv_dx, bin_buffer)
                bin_buffer[:n_grid] /= data.shape[0]
                binned = bin_buffer[:n_grid]
            else:
                binned = linbin_1d_chunked(data, grid, weights=None)
        else:
            w = np.asarray(weights, dtype=np.float64)
            direct_weighted = getattr(_cutils, "linbin_1d_direct_weighted", None)
            if direct_weighted is not None:
                # BaseKDE.fit already normalized the weights to sum one.
                direct_weighted(data, g0, inv_dx, w, bin_buffer)
                binned = bin_buffer[:n_grid]
            else:
                binned = linbin_1d_chunked(data, grid, w)

        # Step 2/3 - Sample the kernel and perform the centered convolution.
        return self._convolve_1d(binned, dx, bw)

    def _evaluate_nd(self, bw: float) -> np.ndarray:
        """Original cartesian-grid convolution path for ``dims >= 2``."""

        # Step 0 - Make sure data points are inside of the grid
        min_grid = np.min(self.grid_points, axis=0)
        max_grid = np.max(self.grid_points, axis=0)

        min_data = np.min(self.data, axis=0)
        max_data = np.max(self.data, axis=0)
        if not ((min_grid < min_data).all() and (max_grid > max_data).all()):
            raise ValueError("Every data point must be inside of the grid.")

        # Step 1 - Obtaining the grid counts
        data = linear_binning(self.data, grid_points=self.grid_points, weights=self.weights)

        # Step 2 - Computing kernel weights
        g_shape = self.grid_points.shape[1]
        num_grid_points = np.array(list(len(np.unique(self.grid_points[:, i])) for i in range(g_shape)))

        num_intervals = num_grid_points - 1
        dx = (max_grid - min_grid) / num_intervals

        # Find the real bandwidth, the support times the desired bw factor
        if self.kernel.finite_support:
            real_bw = self.kernel.support * bw
        else:
            # The parent class should compute this already. If not, compute
            # it again. This optimization only dominates a little with few
            # data points.
            try:
                real_bw = self._kernel_practical_support
            except AttributeError:
                real_bw = self.kernel.practical_support(bw)

        # Compute L, the number of dx'es to move out from 0 in kernel
        L = np.minimum(np.floor(real_bw / dx), num_intervals + 1)
        assert (dx * L <= real_bw).all()

        # Evaluate the kernel once
        grids = [np.linspace(-dx * L, dx * L, int(L * 2 + 1)) for (dx, L) in zip(dx, L)]
        kernel_grid = cartesian(grids)
        kernel_weights = self.kernel(kernel_grid, bw=bw, norm=self.norm)

        # Reshape in preparation to
        kernel_weights = kernel_weights.reshape(*[int(k * 2 + 1) for k in L])
        data = data.reshape(*tuple(num_grid_points))

        # Step 3 - Performing the convolution

        # The following code block suppressed the warning:
        #        anaconda3/lib/python3.6/site-packages/mkl_fft/_numpy_fft.py:
        #            FutureWarning: Using a non-tuple sequence for multidimensional ...
        #        output = mkl_fft.rfftn_numpy(a, s, axes)
        with warnings.catch_warnings():
            warnings.simplefilter("ignore")
            ans = convolve(data, kernel_weights, mode="same").reshape(-1, 1)

        return ans


if __name__ == "__main__":
    import pytest

    # --durations=10  <- May be used to show potentially slow tests
    pytest.main(args=[".", "--doctest-modules", "-v", "--capture=sys"])
