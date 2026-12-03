#!/bin/sh
set -eu
node task_support/baseline.cjs
node task_support/verify-protect.cjs
