#!/usr/bin/env bash
# Compile the library sources and the CSV demo into build/.
set -euo pipefail
cd "$(dirname "$0")"

# On some macOS images `javac` on PATH is only the /usr/bin launcher stub,
# which fails when no JDK is registered, while a real JDK is installed under
# Homebrew or /Library/Java. Prefer an existing working javac; otherwise look
# for a known JDK location and put it on PATH.
if ! javac -version >/dev/null 2>&1; then
    for jh in "${JAVA_HOME:-}" \
              /opt/homebrew/opt/openjdk@21 \
              /opt/homebrew/opt/openjdk@17 \
              /opt/homebrew/opt/openjdk \
              /usr/local/opt/openjdk@21 \
              /usr/local/opt/openjdk@17 \
              /usr/local/opt/openjdk \
              /Library/Java/JavaVirtualMachines/*/Contents/Home; do
        if [ -n "$jh" ] && [ -x "$jh/bin/javac" ]; then
            export JAVA_HOME="$jh"
            export PATH="$jh/bin:$PATH"
            break
        fi
    done
fi

mkdir -p build/classes
javac -nowarn -encoding UTF-8 -d build/classes $(find src/main/java demo -name '*.java')
