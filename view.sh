set -eu
d=$(mktemp -d)
trap 'rm -f "$d/view"; rmdir "$d"' EXIT
c++ -std=c++17 -O2 view.cpp -o "$d/view"
"$d/view"
