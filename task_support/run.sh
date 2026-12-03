#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
export GOPROXY=off GOSUMDB=off GOTOOLCHAIN=local
mode=${1:?baseline or target}
if [[ "$mode" == baseline ]]; then
 go test -json -count=1 -run '^TestReceiptProductionBaseline$' . > task_support/baseline.events.json
 node task_support/assert-events.cjs task_support/baseline.events.json TestReceiptProductionBaseline
elif [[ "$mode" == target ]]; then
 test -f publish_receipts_test.go
 go test -json -count=1 -run '^Test(PublishReceipts|ReceiptProductionBaseline)$' . > task_support/target.events.json
 node task_support/assert-events.cjs task_support/target.events.json TestReceiptProductionBaseline TestPublishReceipts/routing TestPublishReceipts/mixed_confirms TestPublishReceipts/shutdown
else exit 2; fi
