#!/usr/bin/env bash
# Build the extension in place and run the ingest health check against it.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
PY="${PYTHON:-python3}"
export PYO3_PYTHON="$(command -v "$PY")"
cd "$ROOT"
cargo build --release
PKG="$ROOT/target/pylib/blake3"
mkdir -p "$PKG"
for LIB in target/release/libblake3.dylib target/release/libblake3.so; do [ -f "$LIB" ] && break; done
cp "$LIB" "$PKG/blake3.so"
printf 'from .blake3 import *\n\n__doc__ = blake3.__doc__\nif hasattr(blake3, "__all__"):\n    __all__ = blake3.__all__\n' > "$PKG/__init__.py"
PYTHONPATH="$ROOT/target/pylib" "$PY" bench/ingest_check.py
