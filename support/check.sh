#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
export GOTOOLCHAIN=local GOPROXY=off GOSUMDB=off GOWORK=off
exec go test -mod=vendor -count=1 -v . -run '^(TestExistingExecution|TestEvalBlockYieldIncludeNode|TestTryCatch|TestEvalAutoescape)$'
