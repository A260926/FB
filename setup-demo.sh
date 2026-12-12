#!/bin/bash
set -eu
npm ci --ignore-scripts --no-audit --no-fund --prefix .demo-tools
