import sys
from pathlib import Path
import tracemalloc

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from pyrankagg.rankagg import PartialListRankAggregator

panel = [
    {"alto": 2, "blue": 2, "cedar": 1},
    {"alto": 1, "blue": 1, "cedar": 4},
    {"alto": 2, "blue": 2, "cedar": 1, "delta": 5},
]
rank = PartialListRankAggregator()
scores, places = rank.aggregate_ranks(panel)
print("tied scores", scores["alto"], scores["blue"],
      "positions", places["alto"], places["blue"])

sparse = [
    {f"candidate-{(v * 9 + j * 11) % 241}": j // 2 + 1 for j in range(9)}
    for v in range(183)
]
tracemalloc.start()
rank.aggregate_ranks(sparse, stat="median")
print("ranking temporary peak (KiB)", round(tracemalloc.get_traced_memory()[1] / 1024))
tracemalloc.stop()
