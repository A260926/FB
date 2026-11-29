#!/bin/bash
set -euo pipefail
mkdir -p .task-build
flags=(-std=c11 -D_DEFAULT_SOURCE -DCONFIG_CS104_SUPPORT_TLS=0 -DCONFIG_CS104_MAX_CLIENT_CONNECTIONS=4 -Iconfig -Isrc/inc/api -Isrc/inc/internal -Isrc/common/inc -Isrc/hal/inc -Itask_support -pthread)
rm -f .task-build/*.o .task-build/libtask.a
# Include every production C unit in the core, including future additions.
while IFS= read -r src; do
  [[ $src == src/iec60870/cs104/cs104_connection.c ]] && continue
  obj=.task-build/$(echo "$src" | tr / _).o
  cc "${flags[@]}" -c "$src" -o "$obj"
done < <(find src/common src/iec60870 -name '*.c' -type f | sort)
thread=src/hal/thread/linux/thread_linux.c
[[ $(uname -s) == Darwin ]] && thread=src/hal/thread/macos/thread_macos.c
cc "${flags[@]}" -c "$thread" -o .task-build/thread.o
cc "${flags[@]}" -c src/hal/memory/lib_memory.c -o .task-build/memory.o
cc "${flags[@]}" -c task_support/master_unit.c -o .task-build/master.o
cc "${flags[@]}" -c task_support/replay_io.c -o .task-build/replay.o
ar rcs .task-build/libtask.a .task-build/*.o
cc "${flags[@]}" task_support/baseline.c .task-build/libtask.a -o .task-build/baseline
