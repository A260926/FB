#!/usr/bin/env bash
set -u
cd "$(dirname "$0")/.."
out="$TMPDIR/sradone2"
mkdir -p "$out"
cc -O2 tests/ref_float.c -lm -o tests/ref_float
tests/gen_pgm speckle 1 1 "$out/one.pgm"
# also build a constant 200-valued small frame and a near-constant noisy frame
python3 - "$out" <<'PY'
import sys, random
out = sys.argv[1]
random.seed(1)
with open(out+"/const.pgm","w") as f:
    f.write("P2\n20 20\n255\n")
    for _ in range(20): f.write(" ".join(["200"]*20)+"\n")
with open(out+"/nearconst.pgm","w") as f:
    f.write("P2\n20 20\n255\n")
    for _ in range(20): f.write(" ".join(str(200+random.choice((-1,0,1))) for _ in range(20))+"\n")
PY
for fr in one const nearconst; do
	case $fr in
		one) dims="1 1";; const|nearconst) dims="20 20";;
	esac
	set -- $dims
	./srad 6 0.25 "$1" "$2" 4 "$out/$fr.pgm" "$out/${fr}_p.pgm" >/dev/null
	tests/ref_srad  6 0.25 "$1" "$2" "$out/$fr.pgm" "$out/${fr}_rd.pgm"
	tests/ref_float 6 0.25 "$1" "$2" "$out/$fr.pgm" "$out/${fr}_rf.pgm"
	printf '%-10s prod-vs-double:   ' "$fr"; tests/cmp_pgm "$out/${fr}_rd.pgm" "$out/${fr}_p.pgm"
	printf '%-10s prod-vs-floatref: ' "";      tests/cmp_pgm "$out/${fr}_rf.pgm" "$out/${fr}_p.pgm"
done
