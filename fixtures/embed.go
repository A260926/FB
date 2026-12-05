// Package fixtures embeds the synthetic development scenarios so the offline
// editor can load examples without touching the filesystem.
package fixtures

import "embed"

//go:embed *.json
var FS embed.FS
