#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
source scripts/env.sh
rm -rf reports
mkdir reports
bash task_support/run.sh target
go run ./cmd/confirmation-demo > reports/demo.log
cat reports/demo.log
grep -qx 'CONFIRMATION_DEMO_OK verified=2 approvals=2 removed_handle=denied' reports/demo.log
