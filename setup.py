import warnings

from setuptools import Extension, setup

# fastdist is a hand-written CPython C extension: it only needs the Python
# headers, supports float64/float32/int32/int64 inputs directly and powers the
# threaded sspd / hausdorff / discrete Frechet implementations.
ext_modules = [
    Extension("traj_dist.cydist.fastdist", ["traj_dist/cydist/fastdist.c"]),
]

# The remaining metrics still rely on the original Cython modules.  Cython (and
# its numpy headers) is only needed when those extensions are built.
try:
    from Cython.Build import cythonize
    import numpy
except ImportError as exc:
    warnings.warn(
        "Cython/numpy (%s) is not available, so only the fastdist extension is "
        "being built. Install Cython and numpy to build the other metrics." % exc
    )
else:
    _names = ["basic_geographical", "basic_euclidean", "sspd", "dtw", "lcss", "hausdorff",
              "discret_frechet", "frechet", "segment_distance", "sowd", "erp", "edr"]
    cython_extensions = [
        Extension("traj_dist.cydist." + n, ["traj_dist/cydist/%s.pyx" % n],
                  include_dirs=[numpy.get_include()])
        for n in _names
    ]
    ext_modules += cythonize(cython_extensions,
                             compiler_directives={"language_level": 2})

setup(
    name="traj_dist",
    version="1.2",
    license="MIT",
    author="Brendan Guillouet",
    ext_modules=ext_modules,
    install_requires=["numpy>=1.14.0", "Cython>=0.27.3"],
    description="Distance to compare 2D-trajectories in Python/Cython",
    packages=["traj_dist", "traj_dist.cydist", "traj_dist.pydist"],
    url="https://github.com/bguillouet/traj-dist",
)
