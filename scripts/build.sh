#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
export GOENV=off GOFLAGS=-mod=vendor GOTOOLCHAIN=local GOPROXY=off GOSUMDB=off
mkdir -p build
cc -std=c11 -Wall -Wextra -Werror -O2 fixtures/actor.c -o build/actor
go build -o build/workbench ./cmd/workbench
