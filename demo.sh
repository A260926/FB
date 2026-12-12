#!/bin/bash
set -eu
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
bash build-demo.sh example.cpp "$work/demo"
"$work/demo"
