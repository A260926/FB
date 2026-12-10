from setuptools import setup, Extension
from Cython.Build import cythonize
import numpy

_names = ["basic_geographical", "basic_euclidean", "sspd", "dtw", "lcss", "hausdorff",
          "discret_frechet", "frechet", "segment_distance", "sowd", "erp", "edr",
          "_fast_euclidean"]
ext_modules = [Extension("traj_dist.cydist." + n, ["traj_dist/cydist/%s.pyx" % n],
                         include_dirs=[numpy.get_include()]) for n in _names]

setup(
    name="traj_dist",
    version="1.1",
    license="MIT",
    author="Brendan Guillouet",
    ext_modules=cythonize(ext_modules, compiler_directives={"language_level": 2}),
    install_requires=["numpy>=1.14.0", "Cython>=0.27.3"],
    description="Distance to compare 2D-trajectories in Python/Cython",
    packages=["traj_dist", "traj_dist.cydist", "traj_dist.pydist"],
    url="https://github.com/bguillouet/traj-dist",
)
