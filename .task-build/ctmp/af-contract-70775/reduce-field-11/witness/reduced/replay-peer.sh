#!/bin/sh
HERE=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
AF_FAULT_MODE=field AF_FAULT_ID='RBX' AF_FAULT_CAT='ret' "$HERE/fake-peer" "$HERE/case.abi" > "$HERE/peer-replay.log" 2>&1
grep -q '^AFDIFF category=ret' "$HERE/peer-replay.log"
