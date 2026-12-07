#!/bin/sh
set -eu
exec bash "$(dirname "$0")/run.sh" target
