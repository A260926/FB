#!/bin/sh
# 归档回灌前的解压冒烟：吞吐、稀疏大文件、少量坏块。
# 用法: sh tests/decode-smoke.sh   （在仓库根目录执行）

TOP="$(cd "$(dirname "$0")/.." && pwd)"
cd "$TOP" || exit 1
make >/dev/null || { echo "build failed"; exit 1; }
C="$TOP/compress"
W="$(mktemp -d)"
trap 'rm -rf "$W"' EXIT

python3 - "$W" <<'EOF'
import random, sys
w = sys.argv[1]
r = random.Random(7)
words = [''.join(r.choice('abcdefghijklmnopqrstuvwxyz') for _ in range(r.randint(2, 9))) for _ in range(2000)]
out, n = [], 0
while n < 16_000_000:
    l = '2026-%02d-%02d %02d:%02d:%02d node%d app[%d]: %s\n' % (r.randint(1, 12), r.randint(1, 28), r.randint(0, 23),
        r.randint(0, 59), r.randint(0, 59), r.randint(1, 30), r.randint(100, 9999),
        ' '.join(r.choice(words) for _ in range(r.randint(3, 12))))
    out.append(l); n += len(l)
open(w + '/app.log', 'w').write(''.join(out))
img = bytearray(32 * 1024 * 1024)          # 稀疏磁盘镜像：大段 0，零星数据
for i in range(0, len(img), 4 * 1024 * 1024):
    img[i:i + 512] = bytes(r.randrange(256) for _ in range(512))
open(w + '/disk.img', 'wb').write(img)
EOF

"$C" -c "$W/app.log" > "$W/app.log.Z"
"$C" -c "$W/disk.img" > "$W/disk.img.Z"

echo "== text log =="
python3 - "$C" "$W/app.log.Z" "$W/app.log" <<'EOF'
import os, subprocess, sys
c, z, raw = sys.argv[1:4]
best = None
for _ in range(3):
    with open(z, 'rb') as fin, open(os.devnull, 'wb') as fout:
        p = subprocess.Popen([c, '-d', '-c'], stdin=fin, stdout=fout)
        _, st, ru = os.wait4(p.pid, 0)
    t = ru.ru_utime + ru.ru_stime
    best = t if best is None else min(best, t)
mb = os.path.getsize(raw) / 1e6
print('decode throughput: %.0f MB/s (cpu %.3f s for %.1f MB)' % (mb / best, best, mb))
EOF
"$C" -d -c "$W/app.log.Z" | cmp -s - "$W/app.log" && echo "roundtrip: ok" || echo "roundtrip: MISMATCH"

echo "== sparse image =="
"$C" -d -c "$W/disk.img.Z" > "$W/disk.out" 2>"$W/disk.err"
echo "exit status: $?"
cmp -s "$W/disk.out" "$W/disk.img" && echo "roundtrip: ok" || echo "roundtrip: MISMATCH ($(wc -c < "$W/disk.out" | tr -d ' ') of $(wc -c < "$W/disk.img" | tr -d ' ') bytes)"

echo "== damaged copies of the log =="
python3 - "$C" "$W/app.log.Z" <<'EOF'
import random, subprocess, sys
c, z = sys.argv[1:3]
blob = open(z, 'rb').read()[:400_000]
r = random.Random(3)
for k in range(6):
    b = bytearray(blob)
    for _ in range(3):
        j = r.randrange(3, len(b)); b[j] ^= 1 << r.randrange(8)
    p = subprocess.run([c, '-d', '-c'], input=bytes(b), capture_output=True)
    msg = p.stderr.decode(errors='replace').strip().splitlines()
    print('copy %d: exit %d, %d bytes out%s' % (k, p.returncode, len(p.stdout), (', ' + msg[-1][:60]) if msg else ''))
EOF
