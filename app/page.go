package app

import _ "embed"

// indexHTML is the self-contained native-JS debug page served at "/" and
// "/index.html". It has no external dependencies (no CDN, fonts or
// frameworks), so it works from the local cmd/app server and offline.
//
//go:embed web/index.html
var indexHTML []byte
