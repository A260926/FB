#!/bin/sh
# Build worst-case images: 1 MiB block size with multi-block files, and an
# xattr-bearing image.  Outputs go under $TMPDIR/worst.
set -u
ROOT="${1:-$TMPDIR/worst}"
TOOLS="$(cd "$(dirname "$0")/../squashfs-tools" && pwd)"
mkdir -p "$ROOT"
SRC="$ROOT/src"
rm -rf "$SRC"
mkdir -p "$SRC/big" "$SRC/many"

# multi-block regular files (several MiB each, incompressible-ish)
for i in 0 1 2 3 4; do
  { head -c 3000000 /dev/urandom; echo "tail-$i"; } > "$SRC/big/blob$i.bin"
done

# many small files in fragments spread across directories + hard links
for d in $(seq 0 9); do
  mkdir -p "$SRC/many/d$d"
  for i in $(seq 0 199); do
    printf 'data %d %d\n' "$d" "$i" > "$SRC/many/d$d/f$i.txt"
  done
  ln "$SRC/big/blob0.bin" "$SRC/many/d$d/link-to-blob0.bin"
done

echo "source entries: $(find "$SRC" | wc -l)"

for comp in gzip lz4 xz zstd; do
  img="$ROOT/worst-1m-$comp.sqfs"
  "$TOOLS/mksquashfs" "$SRC" "$img" -comp "$comp" -b 1048576 \
    -noappend -no-progress -quiet -mkfs-time 0 || { echo "mkfs $comp failed"; continue; }
  echo "built $img ($(stat -f %z "$img") bytes)"
done

# xattr image (best-effort; xattrs may be restricted on the build host)
XIMG="$ROOT/worst-xattr.sqfs"
xattr -w user.test hello "$SRC/big/blob1.bin" 2>/dev/null && \
  "$TOOLS/mksquashfs" "$SRC" "$XIMG" -comp gzip -b 1048576 \
    -noappend -no-progress -quiet -mkfs-time 0 && echo "built $XIMG" || \
  echo "xattr image skipped (host does not permit user xattrs)"
