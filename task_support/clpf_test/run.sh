#!/bin/bash
#
# Build and run the standalone CLPF test.
#
#   bash task_support/clpf_test/run.sh
#
# It (re)builds the production objects, compiles the independent oracle and the
# production adapter, generates small encoded streams for the whole-frame
# decode path, and runs every subtest at 8 and 10 bit depth.
set -euo pipefail
cd "$(dirname "$0")/../.."

OUT=.task-clpf
mkdir -p "$OUT"

# 1. Production objects (portable/scalar build, same flags as task_support/build.sh)
make -B -o enc/enc_kernels_gen.c -o common/common_kernels_gen.c -j2 \
     ARCH=portable ENCODER_PROGRAM="$OUT/Thorenc" DECODER_PROGRAM="$OUT/Thordec" \
     CFLAGS='-std=c99 -O2 -Icommon' > "$OUT/make.log" 2>&1

CC=${CC:-cc}
WARN='-std=c99 -g -O2 -Wall -Wextra -Icommon -Idec -D_GNU_SOURCE'

# 2. Independent oracle (no production CLPF code) + production adapter + driver
"$CC" $WARN \
  task_support/clpf_test/clpf_oracle.c \
  task_support/clpf_test/clpf_prod_lbd.c \
  task_support/clpf_test/clpf_prod_hbd.c \
  task_support/clpf_test/clpf_prod.c \
  task_support/clpf_test/clpf_test.c \
  common/*.o dec/decode_block.o dec/decode_block_hbd.o dec/decode_frame.o \
  dec/getbits.o dec/getvlc.o dec/read_bits.o \
  -lm -o "$OUT/clpf_test"

# 3. Hand-authored 40x40 sources for the whole-frame decode path (both depths)
"$CC" $WARN task_support/clpf_test/gen_stream_input.c -o "$OUT/gen_stream_input"

PAIRS=()
for depth in 8 10; do
  src="$OUT/stream_${depth}.yuv"
  bit="$OUT/stream_${depth}.bit"
  rec="$OUT/stream_${depth}.rec.yuv"
  dec="$OUT/stream_${depth}.dec.yuv"
  "$OUT/gen_stream_input" 40 40 2 "$depth" "$src"
  "$OUT/Thorenc" -if "$src" -of "$bit" -rf "$rec" \
        -width 40 -height 40 -n 2 -qp 32 -num_reorder_pics 0 -encoder_speed 2 \
        -cdef 0 -clpf 1 -deblocking 0 \
        -bitdepth "$depth" -input_bitdepth "$depth" > "$OUT/enc_${depth}.log" 2>&1
  "$OUT/Thordec" "$bit" "$dec" > "$OUT/dec_${depth}.log" 2>&1
  cmp "$rec" "$dec"   # sanity: encoder reconstruction equals decoder output
  PAIRS+=("$bit" "$rec")
done

# 4. Run the full suite; subtest 7 consumes the encoded stream/recon pairs.
"$OUT/clpf_test" "${PAIRS[@]}"
