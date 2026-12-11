"""ICU monitoring workload on the ALARM network.

Part 1 answers a batch of bedside queries with VariableElimination and
BeliefPropagation and prints both posteriors side by side.
Part 2 asks for the marginal of every unobserved monitor node at once
(``joint=False``) and reports time and peak traced memory.
"""

import time
import tracemalloc
import warnings

import numpy as np

from pgmpy.global_vars import config
from pgmpy.inference import BeliefPropagation, VariableElimination
from pgmpy.utils import get_example_model

warnings.filterwarnings("ignore")
config.set_show_progress(False)

model = get_example_model("alarm")
ve = VariableElimination(model)
bp = BeliefPropagation(model)

bedside = [
    ("HR", {"CO": "LOW", "STROKEVOLUME": "HIGH"}),
    ("HYPOVOLEMIA", {"CVP": "HIGH", "BP": "LOW"}),
    ("DISCONNECT", {"VENTTUBE": "ZERO", "VENTMACH": "HIGH"}),
    ("PULMEMBOLUS", {"SAO2": "LOW", "EXPCO2": "ZERO"}),
    ("LVFAILURE", {"HISTORY": "TRUE", "CVP": "NORMAL"}),
    ("INTUBATION", {"VENTLUNG": "ZERO", "MINVOL": "LOW", "PRESS": "HIGH"}),
]

print("== part 1: bedside queries ==")
for var, ev in bedside:
    a = ve.query([var], evidence=ev).values
    b = bp.query([var], evidence=ev).values
    print(f"P({var} | {ev})")
    print(f"   VE: {np.round(a, 4)}  sum={a.sum():.6f}")
    print(f"   BP: {np.round(b, 4)}  sum={b.sum():.6f}")

print("== part 2: all monitor marginals ==")
evidence = {"HRBP": "HIGH", "SAO2": "LOW", "EXPCO2": "LOW"}
targets = ["HR", "CO", "BP", "CATECHOL", "ARTCO2", "VENTALV", "PVSAT", "SHUNT",
           "TPR", "STROKEVOLUME", "LVEDVOLUME", "CVP", "PCWP", "HISTORY"]
tracemalloc.start()
t = time.perf_counter()
marginals = ve.query(targets, evidence=evidence, joint=False)
elapsed = time.perf_counter() - t
peak = tracemalloc.get_traced_memory()[1]
tracemalloc.stop()
for var in targets[:4]:
    print(f"   {var}: {np.round(marginals[var].values, 4)}")
print(f"{len(targets)} marginals: {elapsed:.2f}s, peak traced memory {peak / 2**20:.1f} MiB")
