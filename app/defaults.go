package app

import _ "embed"

// DefaultScenario is the public synthetic fixture (byte-identical in content
// to data/scenario.json) used when cmd/app cannot find data/scenario.json
// relative to its working directory.
//
//go:embed testdata/scenario.json
var DefaultScenario []byte
