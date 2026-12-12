from time import process_time

import numpy as np

from periodicity_detection import estimate_periodicity


def sensor(count, period):
    phase = np.arange(count) % period * (2*np.pi / period)
    return 3*np.sin(phase + .58) + .64*np.cos(2*phase) - .23*np.sin(3*phase)


def main():
    clean = sensor(451, 41)
    short = sensor(69, 11)
    read_a = estimate_periodicity(clean, method="autocorrelation")
    read_b = estimate_periodicity(clean + (2**25), method="autocorrelation")
    repeated = estimate_periodicity(short, method="find_length")
    print(f"same trace period {read_a}, after zero-offset change {read_b}")
    print(f"short trace expects period 11, default estimate {repeated}")

    rows = [sensor(1351 + shift, period) for shift, period in ((0, 37), (5, 53), (7, 61))]
    start = process_time()
    total = sum(estimate_periodicity(series, method="autocorrelation")
                for _ in range(90) for series in rows)
    print(f"batch CPU {process_time() - start:.6f} s ({total})")


if __name__ == "__main__":
    main()
