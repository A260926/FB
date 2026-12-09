#!/bin/sh
# Point source in a homogeneous 2D acoustic medium, CFS-CPML on all four sides.
# Receivers sit close to the absorbing boundaries; the same run on a much larger
# grid (whose own boundaries are too far away to be seen in the recording
# window) serves as the reflection-free reference.  The script prints the
# relative mismatch between the two recordings and the peak memory of a larger
# PML run next to the same run with the tapered boundary.
set -e
here=$(cd "$(dirname "$0")" && pwd)
root=$(dirname "$here")
make -C "$root" >/dev/null
FD=$root/fdelmodc/fdelmodc
MM=$root/utils/makemod
MW=$root/utils/makewave
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
cd "$work"

dt=0.0004
$MW file_out=wav.su dt=$dt nt=4096 fp=30 shift=1 w=g2 verbose=0
$MM file_base=small.su cp0=1500 ro0=1000 cs0=800 sizex=300 sizez=300 dx=2 dz=2 orig=0,0 verbose=0
$MM file_base=big.su cp0=1500 ro0=1000 cs0=800 sizex=2400 sizez=2400 dx=2 dz=2 orig=0,0 verbose=0

xr="280,280,280,250,8,8,150"
zr="60,150,240,265,60,240,8"
common="ischeme=1 file_src=wav.su src_type=1 rec_type_p=1 dtrcv=$dt tmod=0.6 npml=20 left=2 right=2 top=2 bottom=2 verbose=0"
$FD $common file_cp=small_cp.su file_den=small_ro.su file_rcv=s.su xrcva=$xr zrcva=$zr xsrc=40 zsrc=150
off() { echo "$1" | awk -F, -v o=1050 '{for(i=1;i<=NF;i++) printf "%s%s", (i>1?",":""), $i+o}'; }
$FD $common file_cp=big_cp.su file_den=big_ro.su file_rcv=b.su xrcva=$(off $xr) zrcva=$(off $zr) xsrc=1090 zsrc=1200
echo "boundary reflection (relative L2 vs large-domain reference): $(python3 "$here/su_compare.py" s_rp.su b_rp.su)"

$MM file_base=mem.su cp0=1500 ro0=1000 cs0=800 sizex=1600 sizez=1600 dx=1 dz=1 orig=0,0 verbose=0
rss() {
  if /usr/bin/time -l true >/dev/null 2>&1; then
    /usr/bin/time -l "$@" 2>&1 >/dev/null | awk '/maximum resident set size/ {printf "%.1f MiB\n", $1/1048576}'
  else
    /usr/bin/time -v "$@" 2>&1 >/dev/null | awk -F: '/Maximum resident set size/ {printf "%.1f MiB\n", $2/1024}'
  fi
}
memrun="$FD ischeme=1 file_cp=mem_cp.su file_den=mem_ro.su file_src=wav.su src_type=1 file_rcv=m.su xrcva=800 zrcva=800 rec_type_p=1 dtrcv=$dt xsrc=800 zsrc=800 tmod=0.004 npml=20 verbose=0"
echo "peak RSS, CPML boundary : $(rss $memrun left=2 right=2 top=2 bottom=2)"
echo "peak RSS, taper boundary: $(rss $memrun left=4 right=4 top=4 bottom=4)"
