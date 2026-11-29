#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
for f in libass/ass_karaoke.c libass/ass_karaoke.h examples/karaoke_local.c; do test -s "$f"; done
exec bash task_support/run.sh target
