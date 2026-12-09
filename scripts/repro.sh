#!/bin/sh
# Build xls2csv standalone and run it over the sample workbooks, printing
# exit status, CSV bytes written and peak resident memory for each file.
set -eu
ROOT=$(cd "$(dirname "$0")/.." && pwd)
BUILD=$(mktemp -d "${TMPDIR:-/tmp}/libxls-repro.XXXXXX")
trap 'rm -rf "$BUILD"' EXIT
cat > "$BUILD/config.h" <<'H'
#define HAVE_ICONV 1
#define ICONV_CONST
#define PACKAGE_VERSION "1.6.3"
H
LIBS=""
TIMEFLAG="-v"
if [ "$(uname -s)" = "Darwin" ]; then
  echo '#define HAVE_XLOCALE_H 1' >> "$BUILD/config.h"
  echo '#define HAVE_WCSTOMBS_L 1' >> "$BUILD/config.h"
  LIBS="-liconv"; TIMEFLAG="-l"
fi
${CC:-cc} -O1 -g -I"$BUILD" -I"$ROOT/include" -o "$BUILD/xls2csv" "$ROOT"/src/*.c $LIBS

if [ "$#" -eq 0 ]; then
  set -- "$ROOT"/test/oversized/*.xls "$ROOT"/test/files/*.xls
fi
printf '%-36s %6s %12s %14s\n' file exit csv_bytes peak_rss
for f in "$@"; do
  rc=0
  /usr/bin/time $TIMEFLAG "$BUILD/xls2csv" "$f" > "$BUILD/out.csv" 2> "$BUILD/time.txt" || rc=$?
  rss=$(grep -iE 'maximum resident' "$BUILD/time.txt" | awk '{print $1 ~ /^[0-9]+$/ ? $1 : $NF}')
  [ "$TIMEFLAG" = "-v" ] && rss="${rss}K"
  printf '%-36s %6s %12s %14s\n' "$(basename "$f")" "$rc" "$(wc -c < "$BUILD/out.csv" | tr -d ' ')" "$rss"
done
