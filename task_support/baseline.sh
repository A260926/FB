#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p .task-build/classes
javac -encoding ISO-8859-1 -d .task-build/classes task_support/vendor/macify/org/simplericity/macify/eawt/*.java
find src/main/java -name '*.java' | sort > .task-build/sources
javac -encoding UTF-8 -cp .task-build/classes -sourcepath src/main/java:task_support/vendor/scaling:task_support/vendor/cli -d .task-build/classes @.task-build/sources task_support/PGSProbe.java
java -Djava.awt.headless=true "-Duser.home=$PWD/.task-build/task-config" -cp .task-build/classes PGSProbe
echo N3035_BASELINE_OK
