#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
for f in src/h261/h261_rtp.c src/h261/h261_rtp.h examples/rtp_capture.c; do test -s "$f"; done
exec bash task_support/run.sh target
