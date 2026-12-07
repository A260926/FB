#!/bin/bash
set -euo pipefail
mkdir -p .task-build
if [[ ! -f Makefile || ! -f joe/autoconf.h ]]; then
  ./configure --disable-curses --disable-termcap > .task-build/configure.log 2>&1
fi
rm -f joe/*.o joe/joe .task-build/main.o
make -s -j4 -C joe > .task-build/build.log 2>&1
cc -std=gnu2x -DHAVE_CONFIG_H -Ijoe '-DJOERC="rc/"' '-DJOEDATA="./"' -Dmain=joe_application_main -c joe/main.c -o .task-build/main.o
objects=()
for f in joe/*.o; do [[ $f == joe/main.o ]] || objects+=("$f"); done
rm -f .task-build/production.a
ar rcs .task-build/production.a "${objects[@]}" .task-build/main.o
cc -std=gnu2x -Ijoe -I. task_support/baseline.c .task-build/production.a -lm -o .task-build/baseline
