"""Regression tests for the ingest-service hash performance remediation.

These cover the behavioral guarantees that do not show up in the standard
correctness vectors:

- many open multi-threaded hashers (plus their copies) share one bounded
  thread pool instead of spawning a pool per hasher;
- hashing a large buffer does not block the other Python threads (the GIL is
  released), in every threading mode;
- threading mode and chunking never change the digest.

Only the standard library and `blake3` itself are required, so these run even
where numpy/pytest extras are not installed.
"""

import os
import subprocess
import threading
import time

from blake3 import blake3


def os_threads() -> int:
    """Number of OS threads in the current process."""
    if os.path.isdir("/proc/self/task"):
        return len(os.listdir("/proc/self/task"))
    out = subprocess.run(
        ["ps", "-M", "-p", str(os.getpid())],
        capture_output=True,
        text=True,
    ).stdout
    # `ps -M` prints one header line plus one line per thread.
    return max(0, len(out.strip().splitlines()) - 1)


def test_many_pool_hashers_share_one_bounded_pool() -> None:
    # Requirement 2: 60 in-flight multipart uploads, each with a verification
    # copy, must add far fewer threads than one-pool-per-hasher would. All use
    # max_threads=4, so they share a single 4-thread pool.
    max_threads = 4
    warm = blake3(max_threads=max_threads)
    # Force the shared pool to actually spawn its workers before measuring.
    warm.update(b"x" * (2 << 20))

    baseline = os_threads()
    uploads = [blake3(b"prefix", max_threads=max_threads) for _ in range(60)]
    copies = [h.copy() for h in uploads]
    try:
        extra = os_threads() - baseline
        # The hard requirement is <= 16; a correctly shared pool adds only the
        # workers of the single max_threads=4 pool. Allow generous headroom for
        # unrelated runtime threads on CI machines.
        assert extra <= 16, f"expected <= 16 extra threads, found {extra}"
    finally:
        del copies
        del uploads


def test_large_hash_does_not_block_other_threads() -> None:
    # Requirement 1: while a worker thread hashes a big part, the main thread
    # (standing in for the event loop) must keep getting scheduled.
    part = b"y" * (32 << 20)  # 32 MiB, large enough to take a measurable while

    for label, kwargs in (
        ("single", {"max_threads": 1}),
        ("pool", {"max_threads": 4}),
        ("auto", {"max_threads": blake3.AUTO}),
    ):
        hasher = blake3(**kwargs)
        done = threading.Event()

        def work() -> None:
            for _ in range(3):
                hasher.update(part)
            done.set()

        worker = threading.Thread(target=work)
        worst_gap = 0.0
        last = time.perf_counter()
        start = time.perf_counter()
        worker.start()
        while not done.is_set():
            time.sleep(0.001)
            now = time.perf_counter()
            worst_gap = max(worst_gap, now - last)
            last = now
        worker.join()
        total = time.perf_counter() - start

        # If the GIL were held for the whole hash, the main thread's worst gap
        # would be on the order of the entire run. Requiring it to stay well
        # under half the runtime proves the interpreter kept ticking.
        assert worst_gap < total / 2, (
            f"{label}: event loop stalled for {worst_gap * 1000:.1f} ms of a "
            f"{total * 1000:.1f} ms hash"
        )


def test_digests_match_across_modes_and_chunk_boundaries() -> None:
    # Requirement 5 (byte-identical outputs) for the new chunked/shared paths.
    for size in (0, 1, 2047, 2048, 2049, 1 << 20, (1 << 20) + 7, 3 << 20):
        data = bytes((i * 31 + 7) % 251 for i in range(size))
        expected = blake3(data).digest()

        assert blake3(data, max_threads=4).digest() == expected
        assert blake3(data, max_threads=blake3.AUTO).digest() == expected

        # Incremental updates across the 1 MiB chunk boundary.
        incremental = blake3(max_threads=1)
        view = memoryview(data)
        step = 700_000
        for i in range(0, size, step):
            incremental.update(view[i : i + step])
        assert incremental.digest() == expected

        # Copied hasher keeps the same digest and stays independent afterwards.
        templ = blake3(b"seed", max_threads=4)
        clone = templ.copy()
        assert clone.digest() == templ.digest()
        clone.update(data)
        assert clone.digest() == blake3(b"seed" + data).digest()
        assert templ.digest() == blake3(b"seed").digest()


if __name__ == "__main__":
    test_many_pool_hashers_share_one_bounded_pool()
    test_large_hash_does_not_block_other_threads()
    test_digests_match_across_modes_and_chunk_boundaries()
    print("all performance regression checks passed")
