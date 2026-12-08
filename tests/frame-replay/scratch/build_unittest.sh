#!/bin/sh
set -e
R=/Volumes/UserFBWorkspace/questions/FS44CBB92D5B83U70649/attempts/20261208T173504205155Z/repo
O="$R/tests/frame-replay/scratch/out"
mkdir -p "$O"
cc -O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer \
  -I"$R/lib" -I"$R/programs" -I"$R/tests/tools" -I"$R/tests/unit" \
  "$R/lib/lz4.c" "$R/lib/lz4hc.c" "$R/lib/xxhash.c" "$R/lib/lz4frame.c" "$R/lib/lz4file.c" \
  "$R/tests/unit/unittest.c" "$R/tests/unit/lz4frame_helpers.c" \
  "$R/tests/unit/unittest_lz4.c" "$R/tests/unit/unittest_lz4hc.c" \
  "$R/tests/unit/unittest_lz4frame.c" "$R/tests/unit/unittest_lz4frameMT.c" \
  "$R/tests/tools/datagen.c" "$R/programs/timefn.c" \
  -o "$O/unittest_asan"
echo BUILD_OK
