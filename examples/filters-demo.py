import contextlib
import io
import pathlib
import sys

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[1]))
import jcamp
import numpy as np

data = {
    "title": "Thin-film transmission trace",
    "xunits": "NANOMETERS",
    "yunits": "TRANSMITTANCE",
    "xfactor": 0.125,
    "yfactor": 0.02,
    "x": np.array([438.125, 438.250, 439.875, 441.375]),
    "y": np.array([0.025, 0.000000002, 0.00000100123, 0.07]),
}
with contextlib.redirect_stdout(io.StringIO()):
    text = jcamp.write(data)
    got = jcamp.read(io.StringIO(text))
print("input axis:", data["x"].tolist())
print("read axis:", got["x"].tolist())
print("input weak sample:", data["y"][1])
print("read weak sample:", got["y"][1])
table = next(line for line in text.splitlines() if line.startswith("##XY"))
print("table:", table)
