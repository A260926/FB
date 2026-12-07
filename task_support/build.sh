#!/bin/bash
set -euo pipefail
rm -rf .task-build
mkdir .task-build
(cd .task-build; ../configure --target=generic-gnu --disable-examples --disable-tools --disable-unit-tests --disable-docs --disable-vp8 --disable-webm-io --disable-libyuv --disable-multithread; make -j4 libvpx.a)
