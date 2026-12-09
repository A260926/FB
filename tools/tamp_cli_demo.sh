#!/bin/bash
# Round-trips some of the repository's own sources through tamp_cli, reports
# decode speed, then feeds the decoder a stream that was cut short.
set -euo pipefail
cd "$(dirname "$0")/.."
make -s tamp-cli
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
for i in $(seq 1 12); do cat README.md tamp/_c_src/tamp/*.c tamp/_c_src/tamp/*.h tamp/*.py; done > "$T/plain"
echo "input: $(wc -c < "$T/plain") bytes"
for cfg in "-w 10" "-w 12 -e" "-w 15 -e"; do
    ./build/tamp_cli c $cfg < "$T/plain" > "$T/packed"
    start=$(python3 -c 'import time; print(time.perf_counter())')
    for _ in 1 2 3 4 5; do ./build/tamp_cli d < "$T/packed" > "$T/out"; done
    end=$(python3 -c 'import time; print(time.perf_counter())')
    cmp -s "$T/plain" "$T/out" && same=identical || same=DIFFERENT
    python3 -c "import sys; n=int(sys.argv[1])*5; print('cfg %-9s packed %8s bytes  decode %.1f MB/s  round-trip %s' % (sys.argv[2], sys.argv[3], n/1e6/(float(sys.argv[5])-float(sys.argv[4])), sys.argv[6]))" \
        "$(wc -c < "$T/plain")" "$cfg" "$(wc -c < "$T/packed")" "$start" "$end" "$same"
done
size=$(wc -c < "$T/packed")
head -c $((size * 3 / 5 + 7)) "$T/packed" > "$T/cut"
set +e
./build/tamp_cli d < "$T/cut" > "$T/cut.out"
rc=$?
set -e
echo "stream cut at 60%: exit status $rc, $(wc -c < "$T/cut.out") bytes written"
