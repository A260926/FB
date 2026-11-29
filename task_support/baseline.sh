set -eu
root=$(mktemp -d)
trap 'rm -rf "$root"' EXIT HUP INT TERM
"${CC:-cc}" -std=c99 -O2 -IInclude Source/*.c task_support/baseline.c -lm -o "$root/test"
"$root/test"
