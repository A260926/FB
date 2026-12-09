#!/bin/sh
# Builds unsquashfs/mksquashfs, makes two sample images and runs unsquashfs
# listing on them plus on damaged copies.  Work files go to ./work.
set -u
cd "$(dirname "$0")"
TOOLS=../squashfs-tools
FLAGS="LZO_SUPPORT=0 EXTRA_CFLAGS=-I/opt/homebrew/include EXTRA_LDFLAGS=-L/opt/homebrew/lib"
(cd $TOOLS && make -j4 unsquashfs mksquashfs $FLAGS >/dev/null) || exit 1
cc -O2 -dynamiclib -o heappeak.dylib heappeak.c || exit 1
mkdir -p work
rm -rf work/src work/*.sqfs work/damaged
mkdir -p work/src/etc
for i in 1 2 3 4 5 6 7 8; do echo "config $i" > work/src/etc/c$i.conf; done

# 1. a package-style tree with many symlinks (~36k entries)
python3 - > work/pseudo.txt <<'PY'
for d in range(24):
    print(f"lib{d:02d} D 1700000000 755 0 0")
    for i in range(1500):
        print(f"lib{d:02d}/libmod{i:04d}{'_x' * (i % 9)}.so S 1700000000 777 {i % 40} {i % 7} ../real/m{(i * 7) % 911}.so")
PY
$TOOLS/mksquashfs work/src work/tree.sqfs -pf work/pseudo.txt -noappend -no-progress -quiet -mkfs-time 0 -no-xattrs >/dev/null
echo "== list tree.sqfs"
$TOOLS/unsquashfs -no-progress -lln work/tree.sqfs > work/tree.list; echo "exit $?, $(wc -l < work/tree.list) lines"

# 2. many small files packed into fragments (4K blocks, no export table)
python3 - <<'PY'
import os, random
r = random.Random(7)
for i in range(900):
    d = f"work/src/data/g{i % 9}"
    os.makedirs(d, exist_ok=True)
    open(f"{d}/rec{i:04d}.dat", "wb").write(bytes(r.getrandbits(8) for _ in range(r.randrange(100, 1800))))
PY
$TOOLS/mksquashfs work/src work/small.sqfs -b 4096 -no-exports -noappend -no-progress -quiet -mkfs-time 0 -no-xattrs >/dev/null
echo "== list small.sqfs"
DYLD_INSERT_LIBRARIES=$PWD/heappeak.dylib $TOOLS/unsquashfs -no-progress -lln work/small.sqfs > /dev/null; echo "exit $?"

echo "== damaged copies of small.sqfs"
for f in $(python3 damage.py work/small.sqfs work/damaged); do
	echo "-- $f"
	DYLD_INSERT_LIBRARIES=$PWD/heappeak.dylib $TOOLS/unsquashfs -no-progress -lln "$f" > /dev/null; echo "exit $?"
done
