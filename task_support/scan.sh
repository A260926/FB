#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
file=$1
.task-build/cmake/bin/cppcheck --quiet --enable=warning,style --suppress=checkersReport --library=posix --template='{id}|{severity}|{file}|{line}|{message}' "$file" 2>&1
