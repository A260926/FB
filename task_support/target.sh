#!/bin/bash
set -euo pipefail
flags=(-std=c11 -D_DEFAULT_SOURCE -DCONFIG_CS104_SUPPORT_TLS=0 -DCONFIG_CS104_MAX_CLIENT_CONNECTIONS=4 -Iconfig -Isrc/inc/api -Isrc/inc/internal -Isrc/common/inc -Isrc/hal/inc -Itask_support -I. -pthread -Werror=implicit-function-declaration)
test -s examples/frame_deadline_demo.c
cc "${flags[@]}" task_support/consumer.c .task-build/libtask.a -o .task-build/consumer
.task-build/consumer
cc "${flags[@]}" task_support/driver.c tests/frame_deadline_cases.c .task-build/libtask.a -o .task-build/target
cc "${flags[@]}" examples/frame_deadline_demo.c .task-build/libtask.a -o .task-build/demo
rm -f frame-deadline.txt
.task-build/demo
test -s frame-deadline.txt
expected=$(printf 'delivered=1\nexpired=1')
[[ $(cat frame-deadline.txt) == "$expected" ]]
