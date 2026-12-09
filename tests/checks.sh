#!/usr/bin/env bash
# Static/dynamic checks (test scaffolding).
set -u
cd "$(dirname "$0")/.."
out="$TMPDIR/sradcheck"
mkdir -p "$out"

echo "== warnings =="
for s in src/main.c src/srad.c src/pgm.c src/resize.c src/timer.c; do
	cc -O1 -Wall -Wextra -pthread -c "$s" -o "$out/$(basename "$s" .c).o" || exit 1
done
echo "no warnings"

echo "== AddressSanitizer / UBSan build =="
cc -O1 -g -fsanitize=address,undefined -pthread src/main.c src/srad.c src/pgm.c src/resize.c src/timer.c -lm -o "$out/srad_asan"

echo "== ASan runs: boundary sizes and all phases =="
"$out/srad_asan" 0 0.5 1 1 1 examples/phantom.pgm "$out/z1.pgm" >/dev/null
"$out/srad_asan" 1 0.25 1 1 4 examples/phantom.pgm "$out/o1.pgm" >/dev/null
"$out/srad_asan" 3 0.25 33 33 4 examples/phantom.pgm "$out/t33.pgm" >/dev/null
"$out/srad_asan" 3 0.25 32 32 3 examples/phantom.pgm "$out/t32.pgm" >/dev/null
"$out/srad_asan" 3 0.25 64 65 2 examples/phantom.pgm "$out/t65.pgm" >/dev/null
"$out/srad_asan" 5 0.25 100 97 4 examples/phantom.pgm "$out/t97.pgm" >/dev/null
"$out/srad_asan" 8 0.25 240 256 4 examples/phantom.pgm "$out/tp.pgm" >/dev/null
echo "ASan clean"

echo "== P5 raw input round trip =="
# build a P5 version of the phantom with a tiny converter
cat > "$out/p5.c" <<'EOF'
#include <stdio.h>
#include <ctype.h>
static int hi(FILE*f,int*o){int c;for(;;){c=fgetc(f);if(c==EOF)return-1;if(c=='#'){while(c!='\n'&&c!=EOF)c=fgetc(f);continue;}if(!isspace(c))break;}ungetc(c,f);return fscanf(f,"%d",o)==1?0:-1;}
int main(int argc,char**argv){FILE*f=fopen(argv[1],"rb");char m[3];fread(m,1,2,f);int mg=m[1]-'0',r,c,mv;hi(f,&c);hi(f,&r);hi(f,&mv);fgetc(f);FILE*o=fopen(argv[2],"wb");fprintf(o,"P5\n%d %d\n%d\n",c,r,mv);for(int k=0;k<r*c;k++){int t;if(mg==2){if(fscanf(f,"%d",&t)!=1)return 1;}else t=fgetc(f);fputc(t,o);}return 0;}
EOF
cc -O2 "$out/p5.c" -o "$out/p5"
"$out/p5" examples/phantom.pgm "$out/phantom.p5"
./srad 8 0.25 240 256 4 examples/phantom.pgm "$out/from_p2.pgm" >/dev/null
./srad 8 0.25 240 256 4 "$out/phantom.p5" "$out/from_p5.pgm" >/dev/null
if cmp -s "$out/from_p2.pgm" "$out/from_p5.pgm"; then echo "OK P2 and P5 inputs give identical output"; else echo "FAIL P5 mismatch"; exit 1; fi

echo "== repeat-run determinism =="
for k in 1 2 3; do ./srad 12 0.3 500 480 4 examples/phantom.pgm "$out/rep_$k.pgm" >/dev/null; done
if cmp -s "$out/rep_1.pgm" "$out/rep_2.pgm" && cmp -s "$out/rep_1.pgm" "$out/rep_3.pgm"; then echo "OK repeated runs byte-identical"; else echo "FAIL nondeterministic"; exit 1; fi

echo "== niter=0 identity on resized frames =="
./srad 0 0.5 300 320 4 examples/phantom.pgm "$out/id_big.pgm" >/dev/null
tests/resize_pgm examples/phantom.pgm 300 320 "$out/id_ref.pgm"
if cmp -s "$out/id_big.pgm" "$out/id_ref.pgm"; then echo "OK zero-iter output equals resized raw input"; else echo "FAIL identity"; tests/cmp_pgm "$out/id_big.pgm" "$out/id_ref.pgm"; exit 1; fi
echo "ALL CHECKS PASSED"
