# adwin-kernel

ADWIN (ADaptive WINdowing) drift-detection kernel, extracted from
[river](https://github.com/online-ml/river) `rust_src/adwin.rs`
(commit f9b5e404436a378483bccf3f1bb1d32452832c58, BSD-3-Clause).

- `src/adwin.rs`: `AdaptiveWindowing` (same constructor and accessors as the river kernel).
- `examples/units.rs`: feeds one latency stream in different units and times a long stationary 0/1 stream.

```sh
cargo test --release
cargo run --release --example units
```

## Correctness properties

The constructor parameters and the public method signatures/meanings are
unchanged, and no dependencies are added. Beyond the reference kernel:

- **Unit invariance.** Values are internally rescaled by a power of two into
  the magnitude band `[1, 2)`. Power-of-two products are exact in `f64`
  (including the squared factor used for variances), so multiplying the whole
  stream by any exact constant that introduces no rounding — e.g. any power of
  two, from very small to very large magnitudes — yields bit-identical alarm
  positions and window widths. The cut epsilon is homogeneous in the data
  units: the textbook Bernstein range term uses a range estimated from the
  window's own standard deviation instead of a hard-coded value of one.
- **Small magnitudes.** The internal rescaling prevents variance underflow,
  so half-standard-deviation mean jumps are detected on streams whose native
  magnitude is 1e-3 or far smaller.
- **Bounded false alarms, bounded memory.** Buckets are compressed on every
  insertion into fixed-size slots, so per-update time and the detector's heap
  footprint are independent of the stream length.
- **Exact integer sums.** On integer streams the reported window total equals
  the exact sum of the retained raw values.
