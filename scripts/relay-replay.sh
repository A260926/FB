#!/usr/bin/env bash
# Replays the captured rule-bundle streams in testdata/relay through the relay
# example, one capture per process so a failing capture does not hide the rest.
set -u
cd "$(dirname "$0")/.."
cargo build --release --offline -p quick-protobuf --example rule_relay >/dev/null 2>&1 \
  || { echo "build failed"; exit 1; }
BIN="${CARGO_TARGET_DIR:-target}/release/examples/rule_relay"
for f in testdata/relay/*.bin; do
  "$BIN" "$f" 2>&1 | tail -n 2
  rc=${PIPESTATUS[0]}
  [ "$rc" -ne 0 ] && echo "$f  exit=$rc"
done
exit 0
