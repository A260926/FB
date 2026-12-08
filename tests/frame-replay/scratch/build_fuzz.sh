#!/bin/sh
set -e
R=/Volumes/UserFBWorkspace/questions/FS44CBB92D5B83U70649/attempts/20261208T173504205155Z/repo
L=$R/lib
O="$R/tests/frame-replay/scratch/out"
mkdir -p "$O"
cc -O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer -I"$L" -I"$R/ossfuzz" \
  "$R/ossfuzz/standaloneengine.c" "$R/ossfuzz/decompress_frame_fuzzer.c" \
  "$R/ossfuzz/fuzz_data_producer.c" "$R/ossfuzz/lz4_helpers.c" \
  "$L/lz4.c" "$L/lz4frame.c" "$L/lz4hc.c" "$L/xxhash.c" -o "$O/frame_fuzz_asan"
echo built
