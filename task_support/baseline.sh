#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
ruby -Ilib task_support/baseline.rb
