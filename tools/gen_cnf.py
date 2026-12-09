#!/usr/bin/env python3
"""Deterministic DIMACS CNF generator used for local benchmarking.

usage: gen_cnf.py <family> <seed> <params...> > out.cnf
  r3    <vars> <ratio>                         uniform random 3-SAT
  color <nodes> <avg-degree> <colors>          random graph colouring (one-hot)
  cover <items> <avg-degree> <groups> <group-size> [implication-share]
        pick at least one item from every group, conflicting items exclude
        each other; a share of the conflict edges are implications instead
"""
import itertools, random, sys

def emit(nv, cls):
    out = sys.stdout
    out.write("p cnf %d %d\n" % (nv, len(cls)))
    for c in cls:
        out.write(" ".join(map(str, c)) + " 0\n")

def r3(rng, n, ratio):
    cls = []
    for _ in range(int(round(n * ratio))):
        vs = rng.sample(range(1, n + 1), 3)
        cls.append([v if rng.random() < 0.5 else -v for v in vs])
    return n, cls

def color(rng, n, deg, k):
    edges = set()
    while len(edges) < n * deg // 2:
        a, b = rng.sample(range(n), 2)
        edges.add((min(a, b), max(a, b)))
    v = lambda i, c: i * k + c + 1
    cls = [[v(i, c) for c in range(k)] for i in range(n)]
    for i in range(n):
        for c1, c2 in itertools.combinations(range(k), 2):
            cls.append([-v(i, c1), -v(i, c2)])
    for a, b in sorted(edges):
        for c in range(k):
            cls.append([-v(a, c), -v(b, c)])
    rng.shuffle(cls)
    return n * k, cls

def cover(rng, n, deg, m, size, share=0.0):
    cls, edges = [], set()
    while len(edges) < n * deg // 2:
        a, b = rng.sample(range(1, n + 1), 2)
        edges.add((min(a, b), max(a, b)))
    for a, b in sorted(edges):
        cls.append([-a, b] if rng.random() < share else [-a, -b])
    for _ in range(m):
        cls.append(sorted(rng.sample(range(1, n + 1), size)))
    rng.shuffle(cls)
    return n, cls

def main():
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    fam, rng, a = sys.argv[1], random.Random(int(sys.argv[2])), sys.argv[3:]
    if fam == "r3":
        emit(*r3(rng, int(a[0]), float(a[1])))
    elif fam == "color":
        emit(*color(rng, int(a[0]), int(a[1]), int(a[2])))
    elif fam == "cover":
        emit(*cover(rng, int(a[0]), int(a[1]), int(a[2]), int(a[3]), float(a[4]) if len(a) > 4 else 0.0))
    else:
        sys.exit(__doc__)

if __name__ == "__main__":
    main()
