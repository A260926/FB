package task_support_test

import (
    "fmt"
    "strings"
    "testing"

    "github.com/microcosm-cc/bluemonday"
    "golang.org/x/net/html"
)

func attr(t *testing.T, output, tag, key string) string {
    t.Helper()
    z := html.NewTokenizer(strings.NewReader(output))
    for {
        typ := z.Next()
        if typ == html.ErrorToken { return "" }
        if typ != html.StartTagToken && typ != html.SelfClosingTagToken { continue }
        token := z.Token()
        if token.Data != tag { continue }
        for _, a := range token.Attr {
            if a.Key == key { return a.Val }
        }
    }
}

func TestCurrentProduction(t *testing.T) {
    p := bluemonday.NewPolicy()
    p.AllowElements("div", "a")
    p.AllowAttrs("href").OnElements("a")
    p.AllowStyles("color", "background-image").OnElements("div")
    p.AllowURLSchemes("https")
    normal := p.Sanitize(`<div style="color: red; background-image: url('https://example.invalid/p.png')">ok</div>`)
    want := `color: red; background-image: url('https://example.invalid/p.png')`
    if got := attr(t, normal, "div", "style"); got != want { t.Fatalf("normal style: %q != %q; output=%s", got, want, normal) }
    fmt.Printf("BLUE_NORMAL_OK style=%s\n", attr(t, normal, "div", "style"))

    candidates := p.Sanitize(`<div style="background-image: image-set(url(https://example.invalid/a.png) 1x); color: red">ok</div>`)
    if got := attr(t, candidates, "div", "style"); got != "color: red" { t.Fatalf("image-set current style=%q output=%s", got, candidates) }
    fmt.Printf("BLUE_IMAGE_SET_CURRENT style=%s\n", attr(t, candidates, "div", "style"))

    split := p.Sanitize(`<a href="http://example.invalid/p.png">x</a><div style="background-image: url('http://example.invalid/p.png')">ok</div>`)
    href := attr(t, split, "a", "href")
    style := attr(t, split, "div", "style")
    if href != "" || style != `background-image: url('http://example.invalid/p.png')` { t.Fatalf("current policy split: href=%q style=%q output=%s", href, style, split) }
    fmt.Printf("BLUE_POLICY_SPLIT_OK html_href=empty css_http=retained\n")
}
