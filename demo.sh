set -eu
cd "$(dirname "$0")"
temp=$(mktemp -d)
trap 'rm -rf "$temp"' EXIT
bash build_example.sh "." solid_example.cpp "$temp/measures"
"$temp/measures"
