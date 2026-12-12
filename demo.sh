set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
"${CXX:-c++}" -std=c++17 -O2 -Iinclude contour_example.cpp -o "$tmp/contour_example"
"$tmp/contour_example"
