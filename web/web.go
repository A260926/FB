// Package web 内嵌前端静态资源（index.html / styles.css / app.js），
// 使编译出的单个 Go 二进制即可提供完整本地网页。
package web

import "embed"

//go:embed index.html styles.css app.js
var Files embed.FS
