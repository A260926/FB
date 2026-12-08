#!/bin/sh
set -e
R=/Volumes/UserFBWorkspace/questions/FS44CBB92D5B83U70649/attempts/20261208T173504205155Z/repo
O="$R/tests/frame-replay/scratch/out"
mkdir -p "$O"
cc -O2 -DLZ4_MULTITHREAD=0 -I"$R/lib" -I"$R/programs" -I"$R/tests/tools" \
  "$R/programs/lz4cli.c" "$R/programs/lz4io.c" "$R/programs/bench.c" "$R/tests/tools/datagen.c" \
  "$R/programs/lorem.c" "$R/programs/threadpool.c" "$R/programs/timefn.c" "$R/programs/util.c" \
  "$R/lib/lz4.c" "$R/lib/lz4hc.c" "$R/lib/lz4frame.c" "$R/lib/xxhash.c" \
  -o "$O/lz4" 2>"$O/cli_build.log" || { echo "CLI build failed"; head -20 "$O/cli_build.log"; exit 1; }
echo built
