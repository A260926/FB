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
