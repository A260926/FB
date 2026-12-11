#!/bin/sh
# Fuzz runner with a reference listing.
#
# SquashFS images carry no whole-image checksum, so a mutation in a region the
# requested operation never parses leaves a perfectly decodable image: that is
# a *benign* mutation and an exit code of zero is correct.  A zero-exit case is
# therefore only a failure if its listing differs from the good image's, or if
# the process crashes/hangs or triggers a sanitizer report.
set -u
BIN="$1"
DIR="$2"
GOOD="$3"
ASAN_OPTIONS="${ASAN_OPTIONS:-abort_on_error=1:halt_on_error=1:detect_leaks=0}"
export ASAN_OPTIONS
ref="$DIR/.reference.list"
"$BIN" -no-progress -lln "$GOOD" 2>/dev/null | sort > "$ref"
fails=0
total=0
for img in "$DIR"/*.sqfs; do
	total=$((total + 1))
	out="$DIR/.run-$$.err"
	lst="$DIR/.run-$$.list"
	perl -e 'alarm shift; exec @ARGV' 20 "$BIN" -no-progress -lln "$img" >"$lst" 2>"$out"
	rc=$?
	rep=$(grep -cE 'ERROR: (Address|Undefined)Sanitizer|runtime error' "$out")
	if [ "$rc" -ge 128 ] || [ "$rep" -ne 0 ]; then
		echo "CRASH/REPORT rc=$rc rep=$rep $(basename "$img")"; head -3 "$out"
		fails=$((fails + 1))
	elif [ "$rc" -eq 0 ]; then
		if ! sort "$lst" | cmp -s "$ref" -; then
			echo "SILENT-CORRUPTION $(basename "$img")"
			fails=$((fails + 1))
		fi
	fi
	rm -f "$out" "$lst"
done
rm -f "$ref"
echo "checked=$total failures=$fails"
[ "$fails" -eq 0 ]
