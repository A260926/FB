#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
case "$mode" in baseline|target) ;; *) exit 2;; esac
export GOPROXY=off GOSUMDB=off GOTOOLCHAIN=local
export GOCACHE="$PWD/.task-build/go-cache"
mkdir -p .task-build
if [[ "$mode" == target ]]; then
  test -s css_image_urls_test.go
  test -s examples/css_image_urls/main.go
  go test -mod=vendor -count=1 -v -run '^TestCSSImageURLs' . | tee .task-build/target-tests.log
  grep -q -- '--- PASS: TestCSSImageURLs' .task-build/target-tests.log
  go run -mod=vendor ./examples/css_image_urls | tee .task-build/demo.log
  grep -q 'CSS_IMAGE_URLS_DEMO_OK' .task-build/demo.log
fi
go test -mod=vendor -count=1 -v ./task_support
go test -mod=vendor -count=1 ./... >.task-build/upstream-tests.log 2>&1
printf 'BLUE_UPSTREAM_TESTS_OK\n'
