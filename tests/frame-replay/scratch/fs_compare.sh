#!/bin/sh
set -e
R=/Volumes/UserFBWorkspace/questions/FS44CBB92D5B83U70649/attempts/20261208T173504205155Z/repo
S="$R/tests/frame-replay/scratch"
B="$S/base"
mkdir -p "$B"
git -C "$R" show HEAD:lib/lz4frame.c > "$B/lz4frame.c"
cp "$R/lib/lz4.c" "$R/lib/lz4hc.c" "$R/lib/xxhash.c" "$R/lib/lz4.h" "$R/lib/lz4hc.h" "$R/lib/xxhash.h" "$R/lib/lz4frame.h" "$B/"
# build a freestanding TU that points at the baseline lib
python3 - "$R/tests/compat/freestanding_frame.c" "$B/freestanding_frame.c" "$B" <<'PY'
import sys
src, dst, base = sys.argv[1], sys.argv[2], sys.argv[3]
t = open(src).read().replace('../../lib/', base + '/')
open(dst,'w').write(t)
PY
cc -ffreestanding -nostdinc -isystem "$R/tests/compat/freestanding_include" -DXXH_NAMESPACE=LZ4_ -DDECODER -O2 -fno-stack-protector -Wall -Wextra -Wframe-larger-than=1024 -Werror -I"$B" -c "$B/freestanding_frame.c" -o "$B/fs_base.o"
echo "=== baseline undefined symbols ==="
nm -u "$B/fs_base.o" | awk '{print $NF}' | sort -u
echo "=== new undefined symbols ==="
nm -u "$S/out/freestanding_frame_decoder.o" | awk '{print $NF}' | sort -u
