#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
mode=${1:-baseline}
case "$mode" in baseline|target) ;; *) exit 2;; esac
build=$(mktemp -d "${TMPDIR:-/tmp}/task-section.XXXXXX")
classes="$build/classes"
mkdir "$classes"
find jme3-core/src/main/java jme3-core/src/plugins/java jme3-core/src/tools/java -name '*.java' -type f | LC_ALL=C sort > "$build/sources"
test -s "$build/sources"
printf '%s\n' task_support/Baseline.java >> "$build/sources"
if [ "$mode" = target ]; then
 test -s jme3-core/src/main/java/com/jme3/scene/section/SweptSectionNode.java
 test -s jme3-core/src/main/java/com/jme3/scene/section/KineticCap.java
 test -s task_tests/SweptSectionTests.java
 test -s task_examples/SweptSectionExample.java
 find task_tests task_examples -name '*.java' -type f | LC_ALL=C sort >> "$build/sources"
 printf '%s\n' task_support/TaskChecks.java task_support/TargetMain.java task_support/ApiConsumer.java task_support/ExampleOutputCheck.java >> "$build/sources"
fi
javac --release 17 -d "$classes" @"$build/sources"
classpath="$classes:jme3-core/src/main/resources"
if [ "$mode" = target ]; then
 test -s "$classes/com/jme3/scene/section/SweptSectionNode.class"
 test -s "$classes/com/jme3/scene/section/KineticCap.class"
 java -Djava.awt.headless=true -cp "$classpath" ApiConsumer
 export TASK_DEMO_OUTPUT="$build/demo.json"
 java -Djava.awt.headless=true -cp "$classpath" SweptSectionExample "$TASK_DEMO_OUTPUT"
 test -s "$TASK_DEMO_OUTPUT"
 java -Djava.awt.headless=true -cp "$classpath" ExampleOutputCheck "$TASK_DEMO_OUTPUT"
 java -Djava.awt.headless=true -cp "$classpath" TargetMain > "$build/output.log" 2>&1 || { run_exit=$?; cat "$build/output.log"; exit "$run_exit"; }
 cat "$build/output.log"
 for group in topology kinetic scene; do
  grep -Eq "^GROUP $group checks=[1-9][0-9]* COMPLETE$" "$build/output.log"
 done
 grep -qx 'TARGET_COMPLETE groups=3' "$build/output.log"
fi
java -Djava.awt.headless=true -cp "$classpath" Baseline
