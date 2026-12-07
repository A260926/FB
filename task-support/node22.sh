#!/bin/sh
set -eu
if [ "$(node -p 'process.versions.node.split(".")[0]')" != 22 ]; then
  if [ -x /opt/homebrew/opt/node@22/bin/node ]; then
    PATH="/opt/homebrew/opt/node@22/bin:$PATH"; export PATH
  else
    echo 'This support runner requires Node.js 22.x on PATH' >&2; exit 1
  fi
fi
exec "$@"
