#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
case "${1:-}" in
baseline) node checks/baseline.cjs ;;
target)
 test -s src/rendeer-occlusion.js
 test -s tests/occlusion.test.cjs
 test -s examples/headless-occlusion.cjs
 node task_support/api-consumer.cjs
 run_dir=$(mktemp -d "${TMPDIR:-/tmp}/litegl-target.XXXXXX")
 export TASK_DEMO_OUTPUT="$run_dir/demo.json"
 node examples/headless-occlusion.cjs "$TASK_DEMO_OUTPUT"
 node -e 'const f=require("node:fs"),a=require("node:assert/strict");a.ok(f.statSync(process.argv[1]).size);const x=JSON.parse(f.readFileSync(process.argv[1]));a.ok(Array.isArray(x.views)&&x.views.length>=2)' "$TASK_DEMO_OUTPUT"
 node task_support/driver.cjs "$run_dir/report.json"
 node -e 'const f=require("node:fs"),a=require("node:assert/strict"),x=JSON.parse(f.readFileSync(process.argv[1]));a.equal(x.done,true);for(const g of ["scheduling","membership","rendering"])a.ok(x.counts[g]>0)' "$run_dir/report.json"
 echo TARGET_OK
 ;;
*) exit 2 ;;
esac
