// Command css_image_urls demonstrates Policy.AllowCSSImageURLs: image URLs
// in inline styles are parsed, checked against the same URL policy that
// applies to HTML links, and rewritten in a normalized form.
package main

import (
	"fmt"
	"os"
	"strings"

	"github.com/microcosm-cc/bluemonday"
	"golang.org/x/net/html"
)

func main() {
	p := bluemonday.NewPolicy()
	p.AllowElements("div", "a")
	p.AllowAttrs("href").OnElements("a")
	p.AllowStyles(
		"background-image",
		"border-image-source",
		"list-style-image",
		"color",
	).OnElements("div")
	p.AllowURLSchemes("https")
	p.AllowCSSImageURLs(true)

	in := `<div style="color: red; background-image: image-set(url('https://example.invalid/small.png') 1x, 'https://example.invalid/large.png' 2x type('image/png')), none; border-image-source: url(https://example.invalid/border.png); list-style-image: none">demo</div>`
	out := p.Sanitize(in)
	fmt.Println(out)

	decoded := html.UnescapeString(out)
	for _, want := range []string{
		`color: red`,
		`background-image: image-set(url("https://example.invalid/small.png") 1x, url("https://example.invalid/large.png") 2x type("image/png")), none`,
		`border-image-source: url("https://example.invalid/border.png")`,
		`list-style-image: none`,
	} {
		if !strings.Contains(decoded, want) {
			fmt.Printf("missing %q in %q\n", want, decoded)
			os.Exit(1)
		}
	}

	// A disallowed scheme removes the whole declaration, and the same
	// address is rejected in HTML links and in CSS image candidates alike.
	blocked := p.Sanitize(`<a href="http://example.invalid/x.png">x</a><div style="background-image: url('http://example.invalid/x.png')">y</div>`)
	if strings.Contains(blocked, "http://example.invalid") {
		fmt.Printf("disallowed address survived: %q\n", blocked)
		os.Exit(1)
	}

	// Sanitizing the output a second time is a fixed point.
	if again := p.Sanitize(out); again != out {
		fmt.Printf("not idempotent:\nfirst:  %q\nsecond: %q\n", out, again)
		os.Exit(1)
	}

	fmt.Println("CSS_IMAGE_URLS_DEMO_OK")
}
