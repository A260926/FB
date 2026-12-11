"""Record-linkage style workload: phonetic keys for customer names, then
pairwise comparisons of names and street addresses. Prints the average cost
per call of each function and the CPU time of the whole batch.

    PYTHONPATH=<dir with built jellyfish> python3 benchmarks/linkage_bench.py
"""
import random
import time

import jellyfish

FIRST = ["Robert", "Rupert", "Catherine", "Kathryn", "Knight", "Phillips", "Schmidt",
         "MacDonald", "Thompson", "Hughes", "Christopher", "Zachary", "Elizabeth", "Xavier"]
LAST = ["Smith", "Johnson", "Williams", "Brown", "Garcia", "Miller", "Davis", "Martinez",
        "Wilson", "Anderson", "Taylor", "Moore", "Jackson", "White", "Harris", "Clark"]
STREET = ["Maple", "Oak", "Pennsylvania", "Washington", "Lincoln", "Highland", "Riverside"]
KIND = ["Avenue", "Street", "Boulevard", "Road", "Lane", "Drive"]
CITY = ["Springfield IL 62704", "Portland OR 97205", "Austin TX 78701", "Madison WI 53703"]


def make(rng):
    names = [rng.choice(FIRST) + " " + rng.choice(LAST) for _ in range(4000)]
    name_pairs = [(rng.choice(names), rng.choice(names)) for _ in range(4000)]
    addrs = ["%d %s %s, %s" % (rng.randint(1, 9999), rng.choice(STREET), rng.choice(KIND),
                               rng.choice(CITY)) for _ in range(2000)]
    addr_pairs = [(rng.choice(addrs), rng.choice(addrs)) for _ in range(1000)]
    return names, name_pairs, addr_pairs


def per_call(fn, items, pair):
    t0 = time.perf_counter()
    if pair:
        for a, b in items:
            fn(a, b)
    else:
        for a in items:
            fn(a)
    return (time.perf_counter() - t0) / len(items) * 1e9


def main():
    names, name_pairs, addr_pairs = make(random.Random(2024))
    rows = [
        ("soundex", jellyfish.soundex, names, False),
        ("metaphone", jellyfish.metaphone, names, False),
        ("nysiis", jellyfish.nysiis, names, False),
        ("match_rating_codex", jellyfish.match_rating_codex, [n.replace(" ", "") for n in names], False),
        ("jaro_winkler (names)", jellyfish.jaro_winkler_similarity, name_pairs, True),
        ("levenshtein (names)", jellyfish.levenshtein_distance, name_pairs, True),
        ("damerau (names)", jellyfish.damerau_levenshtein_distance, name_pairs, True),
        ("jaro_winkler (addresses)", jellyfish.jaro_winkler_similarity, addr_pairs, True),
        ("levenshtein (addresses)", jellyfish.levenshtein_distance, addr_pairs, True),
    ]
    for _, fn, items, pair in rows:  # warm up
        per_call(fn, items[:200], pair)
    c0 = time.process_time()
    for label, fn, items, pair in rows:
        print("%-26s %8.0f ns/call" % (label, per_call(fn, items, pair)))
    print("batch cpu time: %.3f s" % (time.process_time() - c0))


if __name__ == "__main__":
    main()
