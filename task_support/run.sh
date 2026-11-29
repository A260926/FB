#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p build
mode=${1:-baseline}
cc -std=c11 -Wall -Wextra -Werror task_support/baseline.c -o build/baseline
./build/baseline
if [[ $mode == target ]]; then
 test -s tests/bank_cfg_cases.cpp
 test -s analysis/bank_cfg.cpp
 test -s examples/bank_cfg.cpp
 c++ -x c++ -std=c++17 -Wall -Wextra -Werror -I. task_support/driver.c analysis/bank_cfg.cpp tests/bank_cfg_cases.cpp -o build/bank_cfg_cases
 set +e
 ./build/bank_cfg_cases > build/target.log 2>&1
 status=$?
 set -e
 cat build/target.log
 [[ $status == 0 ]] || exit "$status"
 for group in decode banks returns fixedpoint incomplete; do
  grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" build/target.log
 done
 grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' build/target.log
 c++ -std=c++17 -Wall -Wextra -Werror -I. analysis/bank_cfg.cpp examples/bank_cfg.cpp -o build/bank_cfg_demo
 ./build/bank_cfg_demo build/demo-fixed.bin build/demo-bank0.bin 0xC000 0 > build/example.log
 cat build/example.log
 grep -Eq '^BANK_CFG_DEMO complete=1 nodes=[1-9][0-9]* edges=[1-9][0-9]*$' build/example.log
elif [[ $mode != baseline ]]; then
 exit 2
fi
