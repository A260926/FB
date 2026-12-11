#!/bin/sh
# Build a ~140k-entry source tree (dirs + symlinks + real hard links),
# pack it with several compressors, and measure unsquashfs heap peaks.
set -u
ROOT="${1:-$TMPDIR/bigtest}"
TOOLS="$(cd "$(dirname "$0")/../squashfs-tools" && pwd)"
mkdir -p "$ROOT"
SRC="$ROOT/src"
rm -rf "$SRC"
mkdir -p "$SRC/real"

# 200 real regular files with content so data blocks exist
for i in $(seq 0 199); do
  { printf 'payload file %04d ' "$i"; head -c 200 /dev/zero | tr '\0' 'x'; echo; } > "$SRC/real/r$(printf %04d $i).dat"
done

# 40 top dirs x 3 subdirs x 1050 symlinks = 126000 symlinks
for d in $(seq 0 39); do
  dd=$(printf %02d "$d")
  for s in 0 1 2; do
    mkdir -p "$SRC/lib$dd/sub$s"
    for i in $(seq 0 1049); do
      ln -s "../real/m$(( (i * 7 + s) % 911 )).so" "$SRC/lib$dd/sub$s/libmod$(printf %04d $i).so"
    done
  done
  # 300 real hard links per top dir, in a separate subdir -> 12000 hard links
  mkdir -p "$SRC/lib$dd/hl"
  for i in $(seq 0 299); do
    ln "$SRC/real/r$(printf %04d $(( i % 200 ))).dat" "$SRC/lib$dd/hl/hl$(printf %04d $i).dat"
  done
done

echo "source entries: $(find "$SRC" | wc -l)"

for comp in gzip lz4 xz zstd; do
  img="$ROOT/big-$comp.sqfs"
  "$TOOLS/mksquashfs" "$SRC" "$img" -comp "$comp" -noappend -no-progress -quiet -mkfs-time 0 -no-xattrs || { echo "mksquashfs $comp failed"; continue; }
  echo "built $img ($(stat -f %z "$img") bytes)"
done
