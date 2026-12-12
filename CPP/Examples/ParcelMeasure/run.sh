#!/bin/sh
set -eu
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
cd "$(dirname "$0")/../../.."
c++ -std=c++17 -O2 -I CPP/Clipper2Lib/include CPP/Examples/ParcelMeasure/main.cpp -o "$work/parcel"
"$work/parcel"
