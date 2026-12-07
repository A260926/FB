#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
export GOENV=off GOFLAGS=-mod=vendor GOPROXY=off GOSUMDB=off GOTOOLCHAIN=local
export GOCACHE="${GOCACHE:-${TMPDIR:-/tmp}/workbench-go-build}" GOMODCACHE="${GOMODCACHE:-${TMPDIR:-/tmp}/workbench-empty-modcache}"
rm -rf reports task_support/generated
mkdir -p reports task_support/generated/consumer task_support/generated/checkresults
for f in draft/edit_test.go examples/draftedit/main.go; do
 if [[ ! -s "$f" ]]; then echo "required nonempty file missing: $f" >&2;exit 1;fi
done
cp task_support/check-results.go.txt task_support/generated/checkresults/main.go
go test ./draft -run '^TestDraft(Preservation|Coverage|Failures)$' -count=1 -json > reports/groups.jsonl
go run ./task_support/generated/checkresults reports/groups.jsonl
go test ./... -count=1
bash task_support/run.sh baseline
cp task_support/consumer/main.go.txt task_support/generated/consumer/main.go
go run ./task_support/generated/consumer
go run ./examples/draftedit fixtures/draft.eml reports/example
go run ./task_support/generated/consumer examples
for f in reports/consumer.json reports/subject.eml reports/inner.eml reports/example/subject.eml reports/example/inner.eml;do test -s "$f";done
