#!/bin/sh
# Build and run the prefix lookup latency report.
set -e
cd "$(dirname "$0")"
${CXX:-c++} -O2 -std=c++17 -I../../include main.cpp -o prefix-latency
./prefix-latency
