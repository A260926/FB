import bz2
import gzip
import tempfile
import time
import tracemalloc
from pathlib import Path

import mrcfile
import numpy as np


def run():
    rng = np.random.default_rng(646)
    scan = rng.integers(-12000, 10000, size=(19, 160, 144), dtype=np.int16).astype(">i2")
    with tempfile.TemporaryDirectory() as tmp:
        source = Path(tmp) / "panel.mrc"
        with mrcfile.new(source) as volume:
            volume.set_data(scan)
            volume.voxel_size = (0.75, 0.75, 2.5)
        for suffix, compress in (("gz", gzip.compress), ("bz2", bz2.compress)):
            packed = source.with_suffix("." + suffix)
            packed.write_bytes(compress(source.read_bytes()))
            tracemalloc.start()
            start = time.process_time()
            with mrcfile.open(packed) as volume:
                pixels = volume.data.size
                checked = volume.validate()
            elapsed = time.process_time() - start
            _, peak = tracemalloc.get_traced_memory()
            tracemalloc.stop()
            print(f"{suffix} data={pixels} valid={checked} tracked_peak={peak} cpu={elapsed:.4f}s")


if __name__ == "__main__":
    run()
