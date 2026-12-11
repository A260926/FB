#!/bin/sh
# Builds libre2 and the logscan workload tool, then runs it on the bundled
# sample log corpus.
set -e
here=$(cd "$(dirname "$0")" && pwd)
make -s -C "$here" -j2
cd "$here"
./obj/logscan sample/patterns.txt sample/lines.txt sample/rare_patterns.txt sample/rare_lines.txt obj/sample_results.txt 3
