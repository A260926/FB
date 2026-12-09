# -*- coding: utf-8 -*-
"""Replay a synthetic season of 2-team and free-for-all matches.

Usage: python3 examples/league_replay.py [season_seed]

Prints the average CPU time per match for each match size and lists the
matches that could not be rated.
"""
import os
import random
import sys
import time

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)),
                                os.pardir))

from trueskill import Rating, TrueSkill  # noqa: E402


def season(rng, n_players=400, n_matches=240):
    pool = [Rating(rng.uniform(5, 45), rng.choice([0.8, 1.5, 3.0, 8.333]))
            for _ in range(n_players)]
    for _ in range(n_matches):
        n_teams = rng.choice([2, 2, 4, 8, 12, 16])
        size = rng.choice([1, 1, 2, 3])
        picked = rng.sample(range(n_players), n_teams * size)
        teams = [tuple(picked[i * size:(i + 1) * size]) for i in range(n_teams)]
        ranks, r = [], 0
        tie = rng.random()
        for i in range(n_teams):
            if i == 0 or rng.random() >= tie:
                r = i
            ranks.append(r)
        rng.shuffle(ranks)
        weights = [tuple(rng.choice([1, 1, 1, 0.5]) for _ in t) for t in teams]
        yield pool, teams, ranks, weights


def main():
    seed = int(sys.argv[1]) if len(sys.argv) > 1 else 2024
    rng = random.Random(seed)
    env = TrueSkill(beta=0.4, tau=0.0, draw_probability=0.1)
    cost, failures = {}, []
    for no, (pool, teams, ranks, weights) in enumerate(season(rng)):
        groups = [tuple(pool[p] for p in t) for t in teams]
        t0 = time.process_time()
        try:
            rated = env.rate(groups, ranks=ranks, weights=weights)
        except Exception as exc:  # report and keep going
            failures.append((no, len(teams), sum(r == ranks[0] for r in ranks),
                             '%s: %s' % (type(exc).__name__, exc)))
            continue
        dt = time.process_time() - t0
        c = cost.setdefault(len(teams), [0, 0.0])
        c[0] += 1
        c[1] += dt
        for t, g in zip(teams, rated):
            for p, new in zip(t, g):
                pool[p] = new
    for n in sorted(cost):
        k, s = cost[n]
        print('%2d teams: %3d matches, %8.2f ms/match' % (n, k, 1000 * s / k))
    print('failed matches: %d' % len(failures))
    for no, n, _, msg in failures[:10]:
        print('  match #%d (%d teams): %s' % (no, n, msg))


if __name__ == '__main__':
    main()
