#!/bin/bash
set -euo pipefail
cc -std=gnu99 -g -Wall -Werror=implicit-function-declaration -DHAVE_CONFIG_H=1 -DUNDER_POSIX -D_GNU_SOURCE \
 -I. -Iinclude -Iinclude/internal -Isrc -Isrc/porting_layer/include -Ithirdparty/sqlite-amalgamation -I.task-build/build \
 "$@" .task-build/build/libinput_host.a .task-build/build/libchewing.a .task-build/build/libsqlite_vendor.a -lpthread -lm
