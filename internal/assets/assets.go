// Package assets 内嵌原生浏览器前端（HTML/CSS/JS，无构建步骤、无外部依赖）。
package assets

import (
	"embed"
	"io/fs"
	"net/http"
)

//go:embed static
var staticFS embed.FS

// Handler 返回提供前端静态文件的 http.Handler（根路径即 index.html）。
func Handler() http.Handler {
	sub, err := fs.Sub(staticFS, "static")
	if err != nil {
		panic(err)
	}
	return http.FileServer(http.FS(sub))
}
