"""Small direction report showing count, gain, and seam behavior."""
import warnings
import tracemalloc
import numpy as np

from spherical_stats import spherical_hist, vectors_to_polar


def main() -> None:
    base = np.array([[0.5, 0.5, 0.7], [-1., 0., 0.], [-1., -0., 0.],
                     [-0., -0., 1.], [0., 0., -1.]])
    with warnings.catch_warnings():
        warnings.simplefilter('ignore', RuntimeWarning)
        unit = base / np.linalg.norm(base, axis=1, keepdims=True)
        scaled = unit * np.array([4, 1, 1, 1, 1])[:, None]
        original = spherical_hist(unit, n_grid=25)[0]
        cycled = spherical_hist(scaled, n_grid=25)[0]
        print(f'original votes={int(original.sum())} after gain={int(cycled.sum())}')
        print('seam:', vectors_to_polar(base)[1][1:3].tolist())
        rng = np.random.default_rng(180)
        field = rng.normal(size=(4096, 3))
        field /= np.linalg.norm(field, axis=1)[:, None]
        tracemalloc.start()
        arrays = spherical_hist(field, n_grid=25)
        peak = tracemalloc.get_traced_memory()[1]
        tracemalloc.stop()
        extra = peak - sum(a.nbytes for a in arrays)
        print(f'extra allocation peak: {extra} bytes')


if __name__ == '__main__':
    main()
