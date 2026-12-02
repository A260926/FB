#!/bin/bash
# Run both the provided h264bitstream SEI baseline regression and the
# Frame Packing Arrangement D.1.26 feature suite.
set -euo pipefail
cd "$(dirname "$0")/.."

echo "==================== baseline (provided) ===================="
bash task_support/baseline.sh

echo
echo "==================== FPA D.1.26 feature suite ==============="
bash task_support/fpa_check.sh

echo
echo "ALL_TASK_CHECKS_OK"
