#!/bin/sh
set -u
R=/Volumes/UserFBWorkspace/questions/FS44CBB92D5B83U70649/attempts/20261208T173504205155Z/repo
S="$R/tests/frame-replay/scratch"
LZ4="$S/out/lz4"
T="$S/cli_test"; mkdir -p "$T"; cd "$T"
fail=0
# mixed data: compressible text + incompressible tail
{ head -c 40000 /dev/zero | tr '\0' 'A'; head -c 30000 /dev/urandom; } 2>/dev/null > src1 || python3 - <<'PY'
import os
open('src1','wb').write(b'A'*40000 + os.urandom(30000))
PY
ls -l src1
python3 - <<'PY'
import os
data = b'A'*40000 + os.urandom(30000)
open('src1','wb').write(data)
open('src2','wb').write(os.urandom(200000))   # fully incompressible, multi-block
open('src3','wb').write(b'hello world '*5000) # tiny compressible
PY
for b in 64KB 256KB 1MB 4MB; do
  for bi in -BI -BD; do
    for extra in "" "--no-frame-crc" "-BX"; do
      tag="${b}_${bi}_${extra:-none}"
      "$LZ4" -B$b $bi $extra -f src1 "c1_$tag.lz4" 2>/dev/null
      "$LZ4" -d -f "c1_$tag.lz4" "d1_$tag" 2>/dev/null
      if cmp -s src1 "d1_$tag"; then echo "OK  $tag"; else echo "FAIL $tag"; fail=1; fi
    done
  done
done
# multi-frame concatenation
"$LZ4" -f src2 a.lz4 && "$LZ4" -f src3 b.lz4 && cat a.lz4 b.lz4 > multi.lz4
"$LZ4" -d -f multi.lz4 multi.out
cat src2 src3 > multi.exp
cmp -s multi.exp multi.out && echo "OK  multiframe" || { echo "FAIL multiframe"; fail=1; }
# skippable frame (magic 0x184D2A50) + normal frame
python3 - <<'PY'
import struct
skip = struct.pack('<II', 0x184D2A50, 7) + b'\x01'*7
frame = open('b.lz4','rb').read()
open('skip.lz4','wb').write(skip+frame)
PY
"$LZ4" -d -f skip.lz4 skip.out
cmp -s src3 skip.out && echo "OK  skippable" || { echo "FAIL skippable"; fail=1; }
# malformed must fail, not succeed
if "$LZ4" -d -f "$R/tests/frame-replay/samples/upload_0412.lz4" bad.out 2>/dev/null; then echo "FAIL malformed accepted"; fail=1; else echo "OK  malformed rejected"; fi
# truncated must fail
head -c 20 "$R/tests/frame-replay/samples/ok_message.lz4" > trunc.lz4
if "$LZ4" -d -f trunc.lz4 trunc.out 2>/dev/null; then echo "FAIL truncated accepted"; fail=1; else echo "OK  truncated rejected"; fi
echo "RESULT fail=$fail"
