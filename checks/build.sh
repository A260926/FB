#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p .task-build
builder=''
for candidate in gmake make; do
  if command -v "$candidate" >/dev/null 2>&1; then
    ver=$("$candidate" --version | head -n 1)
    case "$ver" in 'GNU Make '[4-9].*) builder=$candidate; break;; esac
  fi
done
if [[ -z $builder ]]; then
  if [[ ! -x .task-build/make-4.4.1/make ]]; then
    tar -xzf vendor/make-4.4.1.tar.gz -C .task-build
    (cd .task-build/make-4.4.1; ./configure --disable-nls --without-guile; make -j4)
  fi
  builder="$PWD/.task-build/make-4.4.1/make"
fi
"$builder" -j4 all build/test/test
