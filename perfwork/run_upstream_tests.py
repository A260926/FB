#!/usr/bin/env python3
"""Run the upstream zfec test_zfec.py against the package in ZFEC_BENCH_ROOT
using local stub hypothesis/pyutil (offline environment)."""
import os, sys, unittest

here = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(here, "stubs"))
sys.path.insert(0, os.environ["ZFEC_BENCH_ROOT"])
sys.path.insert(0, os.path.join(here, "..", "zfec", "test"))

import test_zfec

if __name__ == "__main__":
    loader = unittest.TestLoader()
    suite = loader.loadTestsFromModule(test_zfec)
    runner = unittest.TextTestRunner(verbosity=1)
    result = runner.run(suite)
    sys.exit(0 if result.wasSuccessful() else 1)
