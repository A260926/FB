#!/bin/bash
# Run the upstream test/regress.test matrix even in sandboxes where the
# system mktemp/TMPDIR (/var/folders/...) is not writable: a tiny mktemp
# shim redirects temporary output files into .task-build/tmp.
# In a normal environment this is equivalent to running `srcdir=. bash
# test/regress.test` from the repository root.
set -euo pipefail
cd "$(dirname "$0")/.."

mkdir -p .task-build/tmp .task-build/tmpbin
cat > .task-build/tmpbin/mktemp <<'SH'
#!/bin/bash
d="${MKTEMP_SHIM_DIR:-.task-build/tmp}"
mkdir -p "$d"
f="$d/regress-out.$$.$RANDOM.${RANDOM}"
: > "$f"
printf '%s\n' "$f"
SH
chmod +x .task-build/tmpbin/mktemp

# Ensure the regress binary exists.
if [ ! -x test/regress ]; then
  cc -std=c99 -O2 -Wall -Wextra -Wno-unused-parameter -Iinclude \
    src/nestegg.c test/regress.c -lm -o test/regress
fi

PATH="$PWD/.task-build/tmpbin:$PATH" \
MKTEMP_SHIM_DIR="$PWD/.task-build/tmp" \
TMPDIR="$PWD/.task-build/tmp" \
  srcdir=. bash test/regress.test

echo REGRESS_MATRIX_OK
