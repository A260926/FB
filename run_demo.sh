#!/usr/bin/env bash
# Run Kendall's test on the sample CSV files under demo/data (or files given as arguments).
set -euo pipefail
cd "$(dirname "$0")"

# Make sure a real JDK is used even when the only `java` on PATH is the
# macOS /usr/bin launcher stub (see build.sh for the same fallback).
if ! java -version >/dev/null 2>&1; then
    for jh in "${JAVA_HOME:-}" \
              /opt/homebrew/opt/openjdk@21 \
              /opt/homebrew/opt/openjdk@17 \
              /opt/homebrew/opt/openjdk \
              /usr/local/opt/openjdk@21 \
              /usr/local/opt/openjdk@17 \
              /usr/local/opt/openjdk \
              /Library/Java/JavaVirtualMachines/*/Contents/Home; do
        if [ -n "$jh" ] && [ -x "$jh/bin/java" ]; then
            export JAVA_HOME="$jh"
            export PATH="$jh/bin:$PATH"
            break
        fi
    done
fi

./build.sh
if [ $# -eq 0 ]; then set -- demo/data/*.csv; fi
java -cp build/classes KendallCsv "$@"
