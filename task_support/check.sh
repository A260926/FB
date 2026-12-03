#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."

# A JDK may be installed but not on PATH (e.g. a keg-only Homebrew
# openjdk@<n>, or a JDK under /Library/Java/JavaVirtualMachines while the
# /usr/bin/java stub is the only PATH entry).  When the default javac is
# not usable, discover a local JDK and prepend its bin directory.  This is
# a no-op on systems where javac already works.
if ! command -v javac >/dev/null 2>&1 || ! javac -version >/dev/null 2>&1; then
  for candidate in \
      /opt/homebrew/opt/openjdk@21/bin \
      /opt/homebrew/opt/openjdk@17/bin \
      /opt/homebrew/opt/openjdk/bin \
      /usr/local/opt/openjdk@21/bin \
      /usr/local/opt/openjdk@17/bin \
      /usr/local/opt/openjdk/bin \
      /Library/Java/JavaVirtualMachines/*/Contents/Home/bin; do
    if [ -x "$candidate/javac" ] && "$candidate/javac" -version >/dev/null 2>&1; then
      export PATH="$candidate:$PATH"
      break
    fi
  done
fi

bash task_support/baseline.sh
build=$(mktemp -d)
trap 'rm -rf "$build"' EXIT
find core/src/main/java -name '*.java' | sort > "$build/sources.txt"
javac --release 8 -d "$build" @"$build/sources.txt" task_support/ContractTest.java
java -ea -cp "$build" ContractTest | tee "$build/output"
grep -Fx CONTRACT_OK "$build/output"
