#!/bin/sh
# Replays the two ingestion complaints with example/saxpos:
#  1. the same feed gives different event positions depending on how the
#     network delivered it (fixed and pseudo-random chunk sizes);
#  2. peak memory while streaming a large feed.
set -e
cd "$(dirname "$0")/.."
sh example/build-saxpos.sh >/dev/null
work=${TMPDIR:-/tmp}/saxpos-demo.$$
mkdir -p "$work"
trap 'rm -rf "$work"' EXIT

python3 - "$work" <<'PY'
import random, sys
out = sys.argv[1]
random.seed(20261208)
words = ['alpha', 'beta', 'ünï', '日本語', 'x', '€uro', 'naïve', 'Ωmega']
parts = ['<?xml version="1.0" encoding="UTF-8"?>\r\n<feed>\r\n']
for i in range(240):
    t = ' '.join(random.choice(words) for _ in range(random.randint(1, 8)))
    parts.append('<item id="%d"><title>%s</title><v a="%s"/><!-- %d --></item>'
                 % (i, t, random.choice(words), i))
    if i % 9 == 0:
        body = '\r\n'.join(' '.join(random.choice(words) for _ in range(9))
                           for _ in range(random.randint(8, 30)))
        parts.append('\r\n<note>%s</note>\r\n' % body)
parts.append('</feed>\r\n')
open(out + '/feed.xml', 'w', newline='').write(''.join(parts))
rec = '<rec id="1" k="v">some text ünï 日本</rec><!-- c --><?pi d?>'
with open(out + '/stream.xml', 'w', newline='') as f:
    f.write('<?xml version="1.0"?><log>')
    f.write(rec * ((16 << 20) // len(rec.encode())))
    f.write('</log>')
PY

echo "== feed.xml, same bytes, different delivery =="
printf '%-12s ' whole;   ./build/saxpos "$work/feed.xml" | tail -1
for c in 64 512 4096; do
    printf '%-12s ' "-c $c"; ./build/saxpos -c $c "$work/feed.xml" | tail -1
done
for r in 1 2 3; do
    printf '%-12s ' "-r $r"; ./build/saxpos -r $r "$work/feed.xml" | tail -1
done

echo "== stream.xml (16 MiB), peak memory =="
if /usr/bin/time -l true >/dev/null 2>&1; then
    /usr/bin/time -l ./build/saxpos -q "$work/stream.xml" 2>&1 |
        grep -E 'events=|maximum resident'
else
    /usr/bin/time -v ./build/saxpos -q "$work/stream.xml" 2>&1 |
        grep -E 'events=|Maximum resident'
fi
