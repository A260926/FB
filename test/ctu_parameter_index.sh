#!/usr/bin/env bash
#
# Multi-file CTU test for array accesses that use an int parameter as index.
#
# Usage: test/ctu_parameter_index.sh <path-to-cppcheck>
#
# The test scans test/ctu_parameter_index in two ways: a plain multi-file scan
# and a scan that stores analyzer information with --cppcheck-build-dir. Both
# must report the same out of bounds diagnostics, and the diagnostics must be
# recoverable from the stored file information (not from live Token pointers).
#
# On success the script prints CTU_PARAMETER_INDEX_XML_OK.

set -euo pipefail

if [ "$#" -ne 1 ]; then
    echo "usage: $0 <path-to-cppcheck>" >&2
    exit 2
fi

cppcheck=$1
if [ ! -x "$cppcheck" ]; then
    echo "cppcheck executable not found: $cppcheck" >&2
    exit 2
fi
# Make the path absolute before changing directory below.
case "$cppcheck" in
    /*) ;;
    *) cppcheck=$(cd "$(dirname "$cppcheck")" && pwd)/$(basename "$cppcheck") ;;
esac

script_dir=$(cd "$(dirname "$0")" && pwd)
sample="$script_dir/ctu_parameter_index"
repo_root=$(cd "$script_dir/.." && pwd)
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

common=(--platform=unix64 --check-level=exhaustive --max-ctu-depth=5 --xml --quiet)

# Build an XPath string literal for $1 by splitting at single quotes and using
# concat(), so messages containing apostrophes remain valid expressions.
xpath_literal() {
    local s=$1 out="" first=1 part
    local rest=$s
    while true; do
        case "$rest" in
            *\'*)
                part=${rest%%\'*}
                [ $first -eq 1 ] || out+=", "
                out+="'$part', \"'\""
                first=0
                rest=${rest#*\'}
                ;;
            *)
                [ $first -eq 1 ] || out+=", "
                out+="'$rest'"
                break
                ;;
        esac
    done
    printf 'concat(%s)' "$out"
}

# Count diagnostics with the given message and check its severity.
count_msg() {
    # $1 = xml file, $2 = exact message (already XML-decoded)
    local lit
    lit=$(xpath_literal "$2")
    xmllint --xpath \
        "count(/results/errors/error[@id='ctuArrayIndex' and @severity='error' and @msg=$lit])" \
        "$1"
}

# Print "file:line:column" for every location of the matching diagnostic, in the
# order they are reported (entry call, relay, then the access).
locations() {
    # $1 = xml file, $2 = exact message (already XML-decoded)
    local lit count i
    lit=$(xpath_literal "$2")
    count=$(xmllint --xpath \
        "count(/results/errors/error[@id='ctuArrayIndex' and @msg=$lit]/location)" "$1")
    for ((i = 1; i <= count; i++)); do
        xmllint --xpath \
            "concat(/results/errors/error[@id='ctuArrayIndex' and @msg=$lit]/location[$i]/@file, ':', /results/errors/error[@id='ctuArrayIndex' and @msg=$lit]/location[$i]/@line, ':', /results/errors/error[@id='ctuArrayIndex' and @msg=$lit]/location[$i]/@column)" \
            "$1" | tr -d '\n'
        printf '\n'
    done
}

# Compare the reported call chain against an expected newline separated list.
# Paths in the XML are absolute because the sample directory is absolute; strip
# the repository prefix so the comparison can use repository-relative paths.
expect_locations() {
    # $1 = xml file, $2 = message, $3 = expected newline separated locations
    local actual
    actual=$(locations "$1" "$2" | sed "s#$repo_root/##g")
    test "$actual" = "$3" || {
        echo "unexpected call chain for '$2':" >&2
        printf '%s\n' "$actual" >&2
        exit 1
    }
}

check_scan() {
    # $1 = xml file, $2 = label
    local xml=$1
    local label=$2

    xmllint --noout "$xml"

    # Out of bounds: buffer size 80 bytes, accessed at byte offset 80.
    local msg_pos="Array index out of bounds; 'p' buffer size is 80 and it is accessed at offset 80."
    local msg_neg="Array index out of bounds; buffer 'p' is accessed at offset -4."
    local msg_shift="Array index out of bounds; buffer 'p' is accessed at offset -8."

    test "$(count_msg "$xml" "$msg_pos")" = 1 || {
        echo "$label: missing/duplicated positive offset diagnostic" >&2
        exit 1
    }
    test "$(count_msg "$xml" "$msg_neg")" = 1 || {
        echo "$label: missing/duplicated negative index diagnostic" >&2
        exit 1
    }
    test "$(count_msg "$xml" "$msg_shift")" = 1 || {
        echo "$label: missing/duplicated shifted diagnostic" >&2
        exit 1
    }

    # Total number of ctuArrayIndex diagnostics must match (safe and unknown
    # cases must stay quiet, so only these three are expected).
    local total
    total=$(xmllint --xpath "count(/results/errors/error[@id='ctuArrayIndex'])" "$xml")
    test "$total" = 3 || {
        echo "$label: expected exactly 3 ctuArrayIndex diagnostics, got $total" >&2
        exit 1
    }

    # Call chain for the positive offset case: access in sink.c, forwarding call
    # in relay.c and the argument in entry.c, in that display order.
    expect_locations "$xml" "$msg_pos" \
"test/ctu_parameter_index/sink.c:6:5
test/ctu_parameter_index/relay.c:6:9
test/ctu_parameter_index/entry.c:13:27"

    # Negative index chain is the direct caller in negative.c.
    expect_locations "$xml" "$msg_neg" \
"test/ctu_parameter_index/negative.c:6:5
test/ctu_parameter_index/negative.c:12:18"

    # Shifted chain: access, relay and entry.
    expect_locations "$xml" "$msg_shift" \
"test/ctu_parameter_index/shifted.c:6:5
test/ctu_parameter_index/shifted.c:11:17
test/ctu_parameter_index/shifted.c:17:18"

    # The sessions above run from the repository root, so paths are relative.
    # (The script is invoked from the repository root by baseline/run-target.sh.)
}

cd "$(dirname "$script_dir")"/..

# 1) Plain multi-file scan, run from the repository root.
"$cppcheck" "${common[@]}" "$sample" >/dev/null 2>"$work/plain.xml"
check_scan "$work/plain.xml" "plain scan"

# 2) Build directory scan: analyze and store, then reload in a second run that
#    does not re-analyze the sources. The diagnostics must still be reported.
mkdir "$work/builddir"
"$cppcheck" "${common[@]}" --cppcheck-build-dir="$work/builddir" "$sample" >/dev/null 2>"$work/build1.xml"
test -s "$work/builddir/files.txt" || {
    echo "build directory did not record files.txt" >&2
    exit 1
}
check_scan "$work/build1.xml" "build dir scan"

# The new data must be persisted in the analyzer information. The parameter
# forwards and arguments must survive in the XML.
grep -q 'parameter-forward' "$work/builddir"/*.a1 || {
    echo "parameter forwarding data was not saved to the build directory" >&2
    exit 1
}
grep -q 'parameter-argument' "$work/builddir"/*.a1 || {
    echo "parameter argument data was not saved to the build directory" >&2
    exit 1
}
grep -q 'parameter-index' "$work/builddir"/*.a1 || {
    echo "parameter index usage data was not saved to the build directory" >&2
    exit 1
}

# 3) Re-run with the populated build directory. Files whose analysis can be
#    loaded are not re-analyzed; the diagnostics must still be recovered from
#    the stored information alone and match the first pass.
"$cppcheck" "${common[@]}" --cppcheck-build-dir="$work/builddir" "$sample" >/dev/null 2>"$work/build2.xml"
check_scan "$work/build2.xml" "build dir reload"

# The reloaded diagnostics must be identical to the freshly analyzed ones.
grep -E 'ctuArrayIndex|location' "$work/build1.xml" | sort -u > "$work/diag1.txt"
grep -E 'ctuArrayIndex|location' "$work/build2.xml" | sort -u > "$work/diag2.txt"
if ! diff -u "$work/diag1.txt" "$work/diag2.txt" >/dev/null; then
    echo "diagnostics differ between build directory analysis and reload" >&2
    exit 1
fi

echo 'CTU_PARAMETER_INDEX_XML_OK'
