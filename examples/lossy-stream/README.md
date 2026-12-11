# lossy-stream

Decodes an Ogg Opus file as recorded and again with part of its packets
damaged, then reports rejected packets and steady-state heap allocations per
packet for each run.

```
go run ./examples/lossy-stream testdata/lossy-sample.ogg
```
