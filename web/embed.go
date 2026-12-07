// Package web embeds the native HTML/JavaScript/CSS front-end for the cam
// motion designer so the built cmd/app binary is self-contained.
package web

import _ "embed"

// IndexHTML is the single-page interactive application.
//
//go:embed index.html
var IndexHTML []byte
