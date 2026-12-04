#!/bin/bash
set -u
ENC=.task-build/Thorenc
DEC=.task-build/Thordec
A=.task-build/scratch/assets
D=.task-build/scratch/probe
mkdir -p "$D"
COMMON=(-width 64 -height 64 -qp 34 -log2_sb_size 6 -snrcalc 0 -cdef 0 -n 9 -num_reorder_pics 3 -max_num_ref 2 -dyadic_coding 1)

echo "== 10-bit equivalences (stream entry) =="
$ENC -stream_input 1 -if "$A/y4m10_9b.y4m" -of "$D/y4m10.bit" -rf "$D/y4m10.rec" "${COMMON[@]}" >"$D/y4m10.log" 2>&1; echo "y4m10 exit=$?"
$ENC -stream_input 1 -if "$A/raw10_9.yuv" -input_bitdepth 10 -of "$D/raw10.bit" -rf "$D/raw10.rec" "${COMMON[@]}" >"$D/raw10.log" 2>&1; echo "raw10 exit=$?"
$ENC -stream_input 1 -if "$A/raw8_9.yuv" -of "$D/raw8.bit" -rf "$D/raw8.rec" "${COMMON[@]}" >"$D/raw8.log" 2>&1; echo "raw8 exit=$?"
cmp -s "$D/y4m10.bit" "$D/raw10.bit" && echo "Y4M10==RAW10 bit OK" || echo "Y4M10==RAW10 bit DIFF"
cmp -s "$D/y4m10.bit" "$D/raw8.bit"  && echo "Y4M10(v<<2)==RAW8(v) bit OK" || echo "Y4M10==RAW8 bit DIFF"
$DEC "$D/y4m10.bit" "$D/y4m10.dec.yuv" >"$D/y4m10.dec.log" 2>&1; echo "dec y4m10 exit=$? bytes=$(wc -c < "$D/y4m10.dec.yuv")"
$DEC "$D/raw8.bit" "$D/raw8.dec.yuv" >/dev/null 2>&1
cmp -s "$D/y4m10.dec.yuv" "$D/raw8.dec.yuv" && echo "decoded pixels Y4M10==RAW8 OK" || echo "decoded DIFF"
cmp -s "$D/y4m10.rec" "$D/y4m10.dec.yuv" && echo "recon==dec OK" || echo "recon!=dec"

echo "== error cases (expect nonzero) =="
# overlong header X extension (>4096)
python3 - <<'PY'
d='.task-build/scratch/probe'
with open(d+'/bad_header_long.y4m','wb') as f:
    f.write(b"YUV4MPEG2 W64 H64 F30:1 Ip C420jpeg X"+b'A'*5000+b"\nFRAME\n")
    f.write(bytes(6144*2))
# unknown pixel format
with open(d+'/bad_cfmt.y4m','wb') as f:
    f.write(b"YUV4MPEG2 W64 H64 F30:1 Ip C444\nFRAME\n"+bytes(6144*3))
# interlaced
with open(d+'/bad_interlace.y4m','wb') as f:
    f.write(b"YUV4MPEG2 W64 H64 F30:1 It C420jpeg\nFRAME\n"+bytes(6144))
# overlong FRAME label
with open(d+'/bad_marker_long.y4m','wb') as f:
    f.write(b"YUV4MPEG2 W64 H64 F30:1 Ip C420\n")
    f.write(b"FRAME X"+b'B'*5000+b"\n")
    f.write(bytes(6144))
# truncated raw mid-frame (9 frames file cut)
data=open('.task-build/scratch/assets/raw8_9.yuv','rb').read()
with open(d+'/trunc_raw.yuv','wb') as f: f.write(data[:len(data)-123])
# truncated y4m payload
y=open('.task-build/scratch/assets/y4m8c420_9b.y4m','rb').read()
with open(d+'/trunc_y4m.y4m','wb') as f: f.write(y[:len(y)-5000])
# truncated header only
with open(d+'/trunc_header.y4m','wb') as f: f.write(b"YUV4MPEG2 W64 H64")
print("bad assets written")
PY
for t in bad_header_long.y4m bad_cfmt.y4m bad_interlace.y4m bad_marker_long.y4m trunc_y4m.y4m trunc_header.y4m; do
  $ENC -stream_input 1 -if "$D/$t" -of "$D/t.bit" -width 64 -height 64 -cdef 0 -n 9 >"$D/$t.enc.log" 2>&1
  echo "$t exit=$? msg=$(head -1 "$D/$t.enc.log")"
done
$ENC -stream_input 1 -if "$D/trunc_raw.yuv" -of "$D/t.bit" -width 64 -height 64 -cdef 0 -n 9 >"$D/trunc_raw.enc.log" 2>&1
echo "trunc_raw.yuv exit=$? msg=$(head -1 "$D/trunc_raw.enc.log")"
$ENC -stream_input 1 -if "$D/does_not_exist.yuv" -of "$D/t.bit" -width 64 -height 64 -cdef 0 >"$D/missing.enc.log" 2>&1
echo "missing file exit=$? msg=$(head -1 "$D/missing.enc.log")"

echo "== clean EOF boundary with fewer frames than -n (expect 0) =="
$ENC -stream_input 1 -if "$A/raw8_M7.yuv" -of "$D/short.bit" -rf "$D/short.rec" "${COMMON[@]}" >"$D/short.log" 2>&1; echo "shortM7 stream exit=$? recbytes=$(wc -c < "$D/short.rec")"
