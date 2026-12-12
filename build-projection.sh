#!/bin/bash
set -eu
root=$(cd "$(dirname "$0")" && pwd)
c++ -std=c++17 -O3 -I"$root/include" "$root"/src/*.cpp "$1" -o "$2"
