#!/usr/bin/env bash
#
# check_decorrelation.sh
#
# Builds the independent decorrelation reference tests (tests/decorr_reference.c and
# tests/decorr_blocks.c) against the portable C decoder at -O0 and -O2, runs them, and prints
# the number of frames each decorrelation term and the multi-level chain actually compared.
#
# The two test programs are compiled against a private copy of the library sources built with
# WAVPACK_DECORR_OBSERVE, which enables read-only observation hooks.  In a normal library
# build those hooks expand to nothing, so no callbacks or extra state exist.
#
# Finally, the script copies the library sources into a temporary tree, applies two targeted
# mutations to the portable C decoder, and checks that the *same numeric assertions* (not a
# compiler failure, a crash, or a CRC-only report) reject each one:
#
#   mutation 1: term -3 uses the current-frame opposite channel instead of the saved previous
#               opposite value;
#   mutation 2: the negative-term weight clip is removed.
#
# Exit status is non-zero unless every run succeeds and both mutations are rejected for the
# expected reason.

set -u

cd "$(dirname "$0")/.."

CC=${CC:-cc}
BUILD=.task-build/decorr
SRC_DIR=src
TEST_DIR=tests
LIB_SRCS="src/common_utils.c src/decorr_utils.c src/entropy_utils.c src/extra1.c src/extra2.c src/open_utils.c src/open_filename.c src/open_legacy.c src/open_raw.c src/pack.c src/pack_dns.c src/pack_floats.c src/pack_utils.c src/read_words.c src/tags.c src/tag_utils.c src/unpack.c src/unpack_floats.c src/unpack_seek.c src/unpack_utils.c src/write_words.c"
DEFS="-DWAVPACK_DECORR_OBSERVE -DHAVE___BUILTIN_CLZ -DHAVE_FSEEKO"
FAILURES=0

mkdir -p "$BUILD"

# build_lib <opt> <outdir> <srcdir>
build_lib () {
    local opt=$1 outdir=$2 srcdir=$3
    local f o

    rm -rf "$outdir"
    mkdir -p "$outdir"

    for f in $LIB_SRCS; do
        o="$outdir/$(basename "$f" .c).o"
        if ! "$CC" -std=c99 "-$opt" -Wall $DEFS -Iinclude -I"$srcdir" \
              -c "$srcdir/${f#src/}" -o "$o"; then
            echo "BUILD FAILED: $f ($opt)" >&2
            return 1
        fi
    done

    ar rcs "$outdir/libwavpack_observe.a" "$outdir"/*.o
    return 0
}

# build_test <opt> <outdir> <test.c> <binary>
build_test () {
    local opt=$1 outdir=$2 src=$3 bin=$4

    if ! "$CC" -std=c99 "-$opt" -Wall -Iinclude -Isrc -I"$TEST_DIR" \
          "$src" "$outdir/libwavpack_observe.a" -lm -o "$bin"; then
        echo "BUILD FAILED: $src ($opt)" >&2
        return 1
    fi

    return 0
}

run_suite () {
    local opt=$1
    local outdir="$BUILD/$opt"
    local rc=0
    local ref_out blk_out

    echo "=== building reference tests at -$opt ==="
    build_lib "$opt" "$outdir" "$SRC_DIR" || return 1
    build_test "$opt" "$outdir" "$TEST_DIR/decorr_reference.c" "$outdir/decorr_reference" || return 1
    build_test "$opt" "$outdir" "$TEST_DIR/decorr_blocks.c" "$outdir/decorr_blocks" || return 1

    echo "=== running decorr_reference at -$opt ==="
    ref_out=$("$outdir/decorr_reference"); rc=$?
    echo "$ref_out"
    if [ $rc -ne 0 ]; then
        echo "REFERENCE FAILED at -$opt (exit $rc)" >&2
        FAILURES=$((FAILURES + 1))
    fi

    echo "=== running decorr_blocks at -$opt ==="
    blk_out=$("$outdir/decorr_blocks"); rc=$?
    echo "$blk_out"
    if [ $rc -ne 0 ]; then
        echo "BLOCKS FAILED at -$opt (exit $rc)" >&2
        FAILURES=$((FAILURES + 1))
    fi

    # Summarise the per-term and chain comparison counts for this optimisation level.
    echo "--- comparison counts at -$opt ---"
    echo "$ref_out" | grep -E '^(decorr term|multi-level chain)' || true
    echo "$blk_out" | grep -E '^(decorr term|multi-level chain)' || true
    return 0
}

# apply_mutation <srcdir> <which>
#
# Uses only sed/awk so the script depends on nothing beyond a POSIX shell.  Anchored line
# patterns target the exact portable-C decoder statements being mutated.
apply_mutation () {
    local srcdir=$1 which=$2
    local unpackc="$srcdir/unpack.c"
    local localh="$srcdir/wavpack_local.h"

    if [ "$which" = "term3" ]; then
        # term -3 currently:
        #   sam_A = bptr [0] + apply_weight (dpp->weight_A, dpp->samples_A [0]);
        #   update_weight_clip (dpp->weight_A, dpp->delta, dpp->samples_A [0], bptr [0]);
        #   sam_B = bptr [1] + apply_weight (dpp->weight_B, dpp->samples_B [0]);
        #   update_weight_clip (dpp->weight_B, dpp->delta, dpp->samples_B [0], bptr [1]);
        # The mutation substitutes the current opposite channel (bptr[1] for A's source and
        # bptr[0] for B's source) instead of the saved previous opposite value.
        sed -i.bak \
            -e '/case -3:/,/break;/ s/sam_A = bptr \[0\] + apply_weight (dpp->weight_A, dpp->samples_A \[0\]);/sam_A = bptr [0] + apply_weight (dpp->weight_A, bptr [1]);/' \
            -e '/case -3:/,/break;/ s/update_weight_clip (dpp->weight_A, dpp->delta, dpp->samples_A \[0\], bptr \[0\]);/update_weight_clip (dpp->weight_A, dpp->delta, bptr [1], bptr [0]);/' \
            -e '/case -3:/,/break;/ s/sam_B = bptr \[1\] + apply_weight (dpp->weight_B, dpp->samples_B \[0\]);/sam_B = bptr [1] + apply_weight (dpp->weight_B, bptr [0]);/' \
            -e '/case -3:/,/break;/ s/update_weight_clip (dpp->weight_B, dpp->delta, dpp->samples_B \[0\], bptr \[1\]);/update_weight_clip (dpp->weight_B, dpp->delta, bptr [0], bptr [1]);/' \
            "$unpackc"

        rm -f "$unpackc.bak"

        if ! grep -q 'sam_A = bptr \[0\] + apply_weight (dpp->weight_A, bptr \[1\]);' "$unpackc"; then
            echo "MUTATION TARGET NOT FOUND: term3" >&2
            return 1
        fi

        return 0
    fi

    if [ "$which" = "noclip" ]; then
        # Collapse the clipped update macro to the ordinary unclipped update.  The macro spans
        # five physical lines; rebuild it in place with awk.
        awk '
            /^#define update_weight_clip/ { inmacro = 1 }
            inmacro {
                if ($0 ~ /^#define update_weight_clip/) {
                    printf "%s\n", "#define update_weight_clip(weight, delta, source, result) \\"
                    printf "%s\n", "    if (source && result) { const int32_t s = (int32_t) (source ^ result) >> 31; weight = (delta ^ s) + (weight - s); }"
                }
                if ($0 ~ /^[ \t]*}$/) { inmacro = 0 }
                next
            }
            { print }
        ' "$localh" > "$localh.tmp"

        if ! grep -q 'if (source && result) { const int32_t s = (int32_t) (source ^ result) >> 31; weight = (delta ^ s) + (weight - s); }' "$localh.tmp"; then
            rm -f "$localh.tmp"
            echo "MUTATION TARGET NOT FOUND: noclip" >&2
            return 1
        fi

        mv "$localh.tmp" "$localh"
        return 0
    fi

    echo "unknown mutation: $which" >&2
    return 1
}

# Expect the mutation to be rejected by a numeric field mismatch.  A build error, a crash, or
# a CRC-only report does not count.
expect_rejected () {
    local label=$1 bin=$2 out rc
    out=$("$bin" 2>&1); rc=$?
    echo "$out" | tail -3

    if [ $rc -eq 0 ]; then
        echo "MUTATION NOT REJECTED: $label (program exited 0)" >&2
        return 1
    fi

    if ! echo "$out" | grep -q 'DECORR_MISMATCH'; then
        echo "MUTATION NOT REJECTED BY NUMERIC ASSERTION: $label" >&2
        return 1
    fi

    if echo "$out" | grep -q 'DECORR_MISMATCH.*field=crc'; then
        echo "MUTATION ONLY REJECTED BY CRC: $label" >&2
        return 1
    fi

    # Require at least one field other than a generic failure to be named.
    if ! echo "$out" | grep -qE 'field=(pcm|weight_|samples_|source|prediction|output)'; then
        echo "MUTATION NOT REJECTED BY PCM/STATE FIELD: $label" >&2
        return 1
    fi

    echo "mutation rejected ($label) by numeric assertion"
    return 0
}

run_mutation () {
    local which=$1 label=$2
    local tmpsrc="$BUILD/mutation-$which-src"
    local tmpbin="$BUILD/mutation-$which"

    echo "=== mutation check: $label ==="
    rm -rf "$tmpsrc"
    mkdir -p "$tmpsrc"
    cp -R "$SRC_DIR"/*.c "$SRC_DIR"/*.h "$tmpsrc"/

    if ! apply_mutation "$tmpsrc" "$which"; then
        echo "MUTATION PATCH FAILED: $label" >&2
        FAILURES=$((FAILURES + 1))
        return
    fi

    # Build the mutated library and the same tests against it.
    if ! build_lib O1 "$tmpbin" "$tmpsrc" >/dev/null 2>&1; then
        # A compile failure never counts as a numeric rejection.
        echo "MUTATION BUILD FAILED (not a numeric rejection): $label" >&2
        FAILURES=$((FAILURES + 1))
        return
    fi

    if ! build_test O1 "$tmpbin" "$TEST_DIR/decorr_reference.c" "$tmpbin/decorr_reference" >/dev/null 2>&1; then
        echo "MUTATION TEST BUILD FAILED: $label" >&2
        FAILURES=$((FAILURES + 1))
        return
    fi

    if ! build_test O1 "$tmpbin" "$TEST_DIR/decorr_blocks.c" "$tmpbin/decorr_blocks" >/dev/null 2>&1; then
        echo "MUTATION TEST BUILD FAILED: $label" >&2
        FAILURES=$((FAILURES + 1))
        return
    fi

    if ! expect_rejected "$label (reference)" "$tmpbin/decorr_reference"; then
        FAILURES=$((FAILURES + 1))
    fi

    if ! expect_rejected "$label (blocks)" "$tmpbin/decorr_blocks"; then
        FAILURES=$((FAILURES + 1))
    fi
}

run_suite O0
run_suite O2

run_mutation term3 "term -3 uses current opposite channel"
run_mutation noclip "negative-term weight clip removed"

echo
if [ $FAILURES -ne 0 ]; then
    echo "DECORRELATION CHECK FAILED: $FAILURES problem(s)"
    exit 1
fi

echo "DECORRELATION CHECK PASSED"
exit 0
