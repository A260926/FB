set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
"${CC:-cc}" -O2 -std=c11 -Iinclude camera_example.c -o "$tmp/show" -lm
"$tmp/show"
