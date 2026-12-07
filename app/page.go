package app

import _ "embed"

// pageHTML 为工作台单页（原生 HTML/JavaScript，无外部依赖）。
//
//go:embed page.html
var pageHTML []byte
