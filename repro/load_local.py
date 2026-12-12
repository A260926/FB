import pathlib
import sys

root = pathlib.Path(__file__).resolve().parents[1]
sys.path.insert(0, str(root))
for wheel in sorted(root.joinpath("vendor").glob("*.whl")):
    sys.path.insert(0, str(wheel))
