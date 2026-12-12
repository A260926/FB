#!/bin/bash
set -eu
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
bash build-projection.sh preview.cpp "$work/proj"
if [[ "$(uname -s)" == Darwin ]]; then
  /usr/bin/time -l "$work/proj"
else
  "$work/proj"
fi
