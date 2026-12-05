#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
exec bash task_support/run.sh "${1:-baseline}"
