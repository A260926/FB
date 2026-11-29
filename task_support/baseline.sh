#!/bin/bash
set -euo pipefail
export ALSOFT_CONF="$PWD/task_support/alsoft.conf" ALSOFT_LOGLEVEL=0
.task-build/task_baseline
