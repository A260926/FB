#!/usr/bin/env bash
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
cd "$root"
node_bin=${NODE22_BIN:-node}
if [[ $("$node_bin" -p 'process.versions.node.split(".")[0]') != 22 ]]; then
  if [[ -x /opt/homebrew/opt/node@22/bin/node ]]; then
    node_bin=/opt/homebrew/opt/node@22/bin/node
  else
    echo 'Node.js 22.x is required; set NODE22_BIN to its executable.' >&2
    exit 2
  fi
fi
node_bin=$(command -v "$node_bin")
export PATH="$root/src/node_modules/.bin:$(dirname "$node_bin"):$PATH"
export NO_UPDATE_NOTIFIER=1
export npm_config_update_notifier=false
export npm_config_cache="$root/.task-cache/npm"
export XDG_CONFIG_HOME="$root/.task-cache/config"
export NODE_OPTIONS="${NODE_OPTIONS:-} --dns-result-order=ipv4first"
mkdir -p "$npm_config_cache" "$XDG_CONFIG_HOME" node_modules
if [[ ! -e node_modules/ep_etherpad-lite ]]; then
  ln -s ../src node_modules/ep_etherpad-lite
fi
test -f src/node_modules/mocha/bin/mocha.js
case ${1:-baseline} in
  baseline)
    exec "$node_bin" src/node_modules/mocha/bin/mocha.js --timeout 120000 \
      --grep 'sessionsAndGroups[.]js|users are unable to read changesets from other pads' \
      src/tests/backend/specs/api/sessionsAndGroups.js src/tests/backend/specs/messages.js
    ;;
  target)
    for spec in sessionContinuity sessionRenewalClient; do
      test -s "src/tests/backend/specs/$spec.js" || {
        echo "Missing implementation test: src/tests/backend/specs/$spec.js" >&2
        exit 2
      }
    done
    exec "$node_bin" src/node_modules/mocha/bin/mocha.js --timeout 120000 --fail-zero \
      src/tests/backend/specs/sessionContinuity.js src/tests/backend/specs/sessionRenewalClient.js
    ;;
  *) echo 'Usage: bash task_support/run.sh baseline|target' >&2; exit 2 ;;
esac
