#!/bin/bash
set -eu
cd "$(dirname "$0")"
eigen="${EIGEN_INCLUDE:-"$PWD/vendor/eigen"}"
boost="${BOOST_INCLUDE:-/opt/homebrew/include}"
if [[ ! -f "$eigen/Eigen/Dense" && -f /usr/include/eigen3/Eigen/Dense ]]; then
    eigen=/usr/include/eigen3
fi
tmp="$(mktemp -d)"
trap 'rm -rf "$tmp"' EXIT
c++ -std=c++17 -O2 -Isrc -I"$eigen" -I"$boost" sector.cpp -o "$tmp/sector"
"$tmp/sector"
