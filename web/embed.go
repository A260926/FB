// Package web exposes the offline editor assets to the HTTP server.  Using
// go:embed keeps the whole application in a single binary with no runtime file
// dependencies.
package web

import "embed"

//go:embed index.html style.css js/*.js
var FS embed.FS
