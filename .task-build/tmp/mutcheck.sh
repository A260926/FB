#!/usr/bin/env bash
set -e
B=.task-build
for f in "$B"/generated/*.pdg; do
  "$B"/pack_graph_replay --mutate "$f" 27181 "$B/tmp/mo.pdg" >/dev/null
  head -1 "$B/tmp/mo.pdg"
  diff -q "$f" "$B/tmp/mo.pdg" >/dev/null && echo "SAME-as-original"
  "$B"/pack_graph_replay --replay "$B/tmp/mo.pdg" | tail -1
done
