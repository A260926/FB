#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
node task_support/baseline.cjs
