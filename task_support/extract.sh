#!/bin/bash
set -euo pipefail
# Extract unmodified function text, including any future edits, from production.
# Helpers introduced by the task belong in visibility.c and its public header.
awk '/^#define MAX_CHUNKS /{on=1} /^static Model model;/{on=0} on{print}' src/main.c > .task-build/types.h
test -s .task-build/types.h
awk '/^#define XZ_SIZE /{on=1} on{print} /^#define XZ\(/{on=0}' src/main.c > .task-build/core.inc
for name in chunked time_of_day get_daylight find_chunk chunk_distance chunk_visible has_lights dirty_chunk occlusion light_fill compute_chunk generate_chunk gen_chunk_buffer delete_chunks delete_all_chunks check_workers render_chunks _set_block set_block; do
  awk -v name="$name" '($0 ~ "^[A-Za-z_][A-Za-z_ ]*[* ]" name "\\("){on=1;found=1} on{print} on && /^}/{on=0} END{if(!found)exit 1}' src/main.c >> .task-build/core.inc
done
