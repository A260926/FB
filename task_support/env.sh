export GOTOOLCHAIN=local GOPROXY=off GOSUMDB=off GOFLAGS=-mod=vendor
mkdir -p .task-build
export GOCACHE="$PWD/.task-build/go-cache" GOMODCACHE="$PWD/.task-build/module-cache"
