#!/bin/bash
set -euo pipefail
rm -f out/mounts.json
log=$(mktemp)
trap 'rm -f "$log"' EXIT
go run -tags tasktarget ./cmd/mount-demo >"$log" 2>&1
cat "$log"
grep -qx 'MOUNT_DEMO nested=true shared=true encoded=true external=true informational=103,302 flush=200 parent_unchanged=true' "$log"
test -s out/mounts.json
