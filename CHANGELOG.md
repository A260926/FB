## Unreleased

### Improvements

- Re-opening an uncleanly closed WAL now scans the tail segment with large
  buffered reads instead of one read syscall per log frame. Re-opening a
  500k-entry log dropped from ~196ms to ~8ms on the same machine and data set.

### Changes

### Fixed

- A power loss after a segment file was sealed and fsynced but before the
  rotation was recorded in metadata no longer wedges the WAL: recovery detects
  the durable seal, completes the interrupted rotation and leaves an unsealed
  tail, so appends work immediately after restart instead of failing forever
  with `segment is sealed`. Orphaned segment files left by the interrupted
  rotation are pruned before recovery so repeated crashes recover as well.
- Tail recovery only treats a segment as durably sealed when the index frame is
  part of a batch whose commit CRC validates; a torn seal batch can no longer
  be mistaken for a committed seal.

### Security
