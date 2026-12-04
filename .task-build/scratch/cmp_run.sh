#!/bin/bash
set -u
# Run from the repository root.
ENC=.task-build/Thorenc
DEC=.task-build/Thordec
A=.task-build/scratch/assets
D=.task-build/scratch/cmp
mkdir -p "$D"

run_one() {
  local name="$1" mode="$2" input="$3"; shift 3
  local log="$D/$name.$mode.log"
  if [[ "$mode" == seek ]]; then
    "$ENC" -if "$input" -of "$D/$name.seek.bit" -rf "$D/$name.seek.rec" "$@" >"$log" 2>&1
  elif [[ "$mode" == file ]]; then
    "$ENC" -stream_input 1 -if "$input" -of "$D/$name.file.bit" -rf "$D/$name.file.rec" "$@" >"$log" 2>&1
  else
    cat "$input" | "$ENC" -stream_input 1 -if - -of "$D/$name.stdin.bit" -rf "$D/$name.stdin.rec" "$@" >"$log" 2>&1
  fi
  echo $?
}

cmp_case() {
  local name="$1" input="$2"; shift 2
  local common=(-width 64 -height 64 -qp 34 -log2_sb_size 6 -snrcalc 0 -cdef 0)
  local s1 s2 s3 rb="OK" rr="OK" seq
  s1=$(run_one "$name" seek "$input" "${common[@]}" "$@")
  s2=$(run_one "$name" file "$input" "${common[@]}" "$@")
  s3=$(run_one "$name" stdin "$input" "${common[@]}" "$@")
  cmp -s "$D/$name.seek.bit" "$D/$name.file.bit"  || rb="BIT-FILE-DIFF"
  cmp -s "$D/$name.seek.bit" "$D/$name.stdin.bit" || rb="BIT-STDIN-DIFF"
  cmp -s "$D/$name.seek.rec" "$D/$name.file.rec"  || rr="REC-FILE-DIFF"
  cmp -s "$D/$name.seek.rec" "$D/$name.stdin.rec" || rr="REC-STDIN-DIFF"
  seq=$(awk '/^[ ]*[0-9]+ [IPB] / {printf "%s%s", sep, $1; sep=","} END {print ""}' "$D/$name.stdin.log")
  echo "$name exits=$s1/$s2/$s3 bit=$rb rec=$rr seq=[$seq]"
}

python3 .task-build/scratch/gen.py "$A" 32 >/dev/null
python3 - <<'PYEOF'
import sys
sys.path.insert(0,'.task-build/scratch')
from gen import write_raw8, write_raw10, write_y4m10, write_y4m8
d='.task-build/scratch/assets'
write_raw8(f'{d}/raw8_32.yuv',32)
write_raw10(f'{d}/raw10_9.yuv',9)
write_y4m10(f'{d}/y4m10_9b.y4m',9, tags=True)
write_y4m8(f'{d}/y4m8tags_9b.y4m',9,'C420',tags=True)
write_y4m8(f'{d}/y4m8jpeg_9b.y4m',9,'C420jpeg')
write_y4m8(f'{d}/y4m8c420_9b.y4m',9,'C420')
print("assets ok")
PYEOF

cmp_case skip2_n9_nrp3   "$A/raw8_9.yuv"   -skip 2 -n 9  -num_reorder_pics 3  -max_num_ref 2 -dyadic_coding 1
cmp_case skip4_n8_nrp3    "$A/raw8_16.yuv"  -skip 4 -n 8  -num_reorder_pics 3  -max_num_ref 2 -dyadic_coding 1
cmp_case n32_nrp0         "$A/raw8_32.yuv"  -n 32         -num_reorder_pics 0  -max_num_ref 1
cmp_case n32_nrp1         "$A/raw8_32.yuv"  -n 32         -num_reorder_pics 1  -max_num_ref 2 -dyadic_coding 1
cmp_case n32_nrp3         "$A/raw8_32.yuv"  -n 32         -num_reorder_pics 3  -max_num_ref 2 -dyadic_coding 1
cmp_case n32_nrp7         "$A/raw8_32.yuv"  -n 32         -num_reorder_pics 7  -max_num_ref 2 -dyadic_coding 1
cmp_case n32_nrp15        "$A/raw8_32.yuv"  -n 32         -num_reorder_pics 15 -max_num_ref 2 -dyadic_coding 1
cmp_case n20_nrp3_dy0     "$A/raw8_32.yuv"  -n 20         -num_reorder_pics 3  -max_num_ref 2 -dyadic_coding 0
cmp_case n16_nrp2_dy1auto "$A/raw8_16.yuv"  -n 16         -num_reorder_pics 2  -max_num_ref 2 -dyadic_coding 1
cmp_case shortM7_n9       "$A/raw8_M7.yuv"  -n 9          -num_reorder_pics 3  -max_num_ref 2 -dyadic_coding 1
cmp_case shortM4_n9       "$A/raw8_M4.yuv"  -n 9          -num_reorder_pics 3  -max_num_ref 2 -dyadic_coding 1
cmp_case shortM3_skip2    "$A/raw8_M3.yuv"  -skip 2 -n 9  -num_reorder_pics 3  -max_num_ref 2 -dyadic_coding 1

# Y4M vs equivalent raw through the stream entry only
y4m_case() {
  local name="$1" input="$2" rawinput="$3"; shift 3
  local common=(-width 64 -height 64 -qp 34 -log2_sb_size 6 -snrcalc 0 -cdef 0 -n 9 -num_reorder_pics 3 -max_num_ref 2 -dyadic_coding 1)
  "$ENC" -stream_input 1 -if "$input" -of "$D/$name.y4m.bit" -rf "$D/$name.y4m.rec" "${common[@]}" >"$D/$name.y4m.log" 2>&1; local a=$?
  "$ENC" -stream_input 1 -if "$rawinput" -of "$D/$name.raw.bit" -rf "$D/$name.raw.rec" "${common[@]}" >"$D/$name.raw.log" 2>&1; local b=$?
  local rb=OK rr=OK
  cmp -s "$D/$name.y4m.bit" "$D/$name.raw.bit" || rb=BIT-DIFF
  cmp -s "$D/$name.y4m.rec" "$D/$name.raw.rec" || rr=REC-DIFF
  "$DEC" "$D/$name.y4m.bit" "$D/$name.y4m.dec.yuv" >/dev/null 2>&1
  "$DEC" "$D/$name.raw.bit" "$D/$name.raw.dec.yuv" >/dev/null 2>&1
  local db=OK
  cmp -s "$D/$name.y4m.dec.yuv" "$D/$name.raw.dec.yuv" || db=DEC-DIFF
  echo "$name exits=$a/$b bit=$rb rec=$rr dec=$db decbytes=$(wc -c < "$D/$name.y4m.dec.yuv")"
}
y4m_case y4m8jpeg_eq_raw8   "$A/y4m8jpeg_9b.y4m" "$A/raw8_9.yuv"
y4m_case y4m8c420_eq_raw8   "$A/y4m8c420_9b.y4m" "$A/raw8_9.yuv"
y4m_case y4m8tags_eq_plain  "$A/y4m8tags_9b.y4m" "$A/y4m8c420_9b.y4m"
y4m_case y4m10_eq_raw10     "$A/y4m10_9b.y4m"    "$A/raw10_9.yuv"
# y4m10 samples are raw8 values shifted left 2 -> equivalent to plain raw8
y4m_case y4m10_eq_raw8shift "$A/y4m10_9b.y4m"    "$A/raw8_9.yuv"
