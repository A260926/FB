#!/bin/sh
set -eu
root=$(CDPATH= cd -- "$(dirname "$0")" && pwd)
out="$1"
shift
include="$(python3 -B -c 'import sysconfig; print(sysconfig.get_path("include"))')"
suffix="$(python3 -B -c 'import sysconfig; print(sysconfig.get_config_var("EXT_SUFFIX"))')"
case "$(uname -s)" in
    Darwin) set -- -bundle -undefined dynamic_lookup "$@" ;;
    *) set -- -shared -fPIC "$@" ;;
esac
cc -std=c99 -O2 "$@" -I"$include" -I"$root" -o "$out/_perlin$suffix"
