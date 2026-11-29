#!/bin/sh
set -eu
GOPROXY=off GOSUMDB=off GOTOOLCHAIN=local go test -count=1 -run 'TestParseHeader|TestDuration' -v .
