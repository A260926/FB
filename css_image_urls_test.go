// Copyright (c) 2014, David Kitchen <david@buro9.com>
//
// All rights reserved.
//
// Redistribution and use in source and binary forms, with or without
// modification, are permitted provided that the following conditions are met:
//
// * Redistributions of source code must retain the above copyright notice, this
//   list of conditions and the following disclaimer.
//
// * Redistributions in binary form must reproduce the above copyright notice,
//   this list of conditions and the following disclaimer in the documentation
//   and/or other materials provided with the distribution.
//
// * Neither the name of the organisation (Microcosm) nor the names of its
//   contributors may be used to endorse or promote products derived from
//   this software without specific prior written permission.
//
// THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
// AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
// IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
// DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE
// FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
// DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR
// SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER
// CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY,
// OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
// OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

package bluemonday

import (
	"net/url"
	"reflect"
	"regexp"
	"strings"
	"testing"

	"golang.org/x/net/html"
)

// cssImageURLsAttr returns the value of the attribute key on the first
// element named tag in the HTML output, with HTML character references
// already decoded by the HTML tokenizer.
func cssImageURLsAttr(output, tag, key string) string {
	z := html.NewTokenizer(strings.NewReader(output))
	for {
		typ := z.Next()
		if typ == html.ErrorToken {
			return ""
		}
		if typ != html.StartTagToken && typ != html.SelfClosingTagToken {
			continue
		}
		token := z.Token()
		if token.Data != tag {
			continue
		}
		for _, a := range token.Attr {
			if a.Key == key {
				return a.Val
			}
		}
		return ""
	}
}

// newCSSImageURLsPolicy returns a policy that allows the three CSS image
// properties (with their default handlers) plus color on div elements,
// allows https URLs and enables CSS image URL handling.
func newCSSImageURLsPolicy() *Policy {
	p := NewPolicy()
	p.AllowElements("div")
	p.AllowStyles(
		"background-image",
		"border-image-source",
		"list-style-image",
		"color",
	).OnElements("div")
	p.AllowURLSchemes("https")
	p.AllowCSSImageURLs(true)
	return p
}

func TestCSSImageURLsBasicValues(t *testing.T) {
	p := newCSSImageURLsPolicy()
	tests := []struct {
		name string
		in   string
		want string
	}{
		{
			name: "none",
			in:   `background-image: none`,
			want: `background-image: none`,
		},
		{
			name: "none uppercase",
			in:   `background-image: NONE`,
			want: `background-image: none`,
		},
		{
			name: "quoted url",
			in:   `background-image: url('https://example.invalid/a.png')`,
			want: `background-image: url("https://example.invalid/a.png")`,
		},
		{
			name: "unquoted url",
			in:   `background-image: url(https://example.invalid/a.png)`,
			want: `background-image: url("https://example.invalid/a.png")`,
		},
		{
			name: "url keyword case",
			in:   `background-image: URL('https://example.invalid/a.png')`,
			want: `background-image: url("https://example.invalid/a.png")`,
		},
		{
			name: "image-set keyword case",
			in:   `background-image: IMAGE-SET('https://example.invalid/a.png' 1x)`,
			want: `background-image: image-set(url("https://example.invalid/a.png") 1x)`,
		},
		{
			name: "escaped function name",
			in:   `background-image: ur\6c('https://example.invalid/a.png')`,
			want: `background-image: url("https://example.invalid/a.png")`,
		},
		{
			name: "escaped image-set name",
			in:   `background-image: image-\73 et('https://example.invalid/a.png' 1x)`,
			want: `background-image: image-set(url("https://example.invalid/a.png") 1x)`,
		},
		{
			name: "escaped scheme allowed",
			in:   `background-image: url('http\73://example.invalid/a.png')`,
			want: `background-image: url("https://example.invalid/a.png")`,
		},
		{
			name: "escaped scheme rejected",
			in:   `background-image: url('jav\61 script:alert(1)')`,
			want: ``,
		},
		{
			name: "comments between tokens",
			in:   `background-image: /*a*/ image-set(/*b*/ url('https://example.invalid/a.png') /*c*/ 1x /*d*/, /*e*/ 'https://example.invalid/b.png' /*f*/ 2x /*g*/)`,
			want: `background-image: image-set(url("https://example.invalid/a.png") 1x, url("https://example.invalid/b.png") 2x)`,
		},
		{
			name: "comma inside string does not split candidates",
			in:   `background-image: image-set('https://example.invalid/a,b.png' 1x, url('https://example.invalid/c.png') 2x)`,
			want: `background-image: image-set(url("https://example.invalid/a,b.png") 1x, url("https://example.invalid/c.png") 2x)`,
		},
		{
			name: "comma inside url does not split layers",
			in:   `background-image: url('https://example.invalid/a,b.png'), none`,
			want: `background-image: url("https://example.invalid/a,b.png"), none`,
		},
		{
			name: "layer list",
			in:   `background-image: url('https://example.invalid/a.png'), none, image-set('https://example.invalid/b.png' 2x)`,
			want: `background-image: url("https://example.invalid/a.png"), none, image-set(url("https://example.invalid/b.png") 2x)`,
		},
		{
			name: "image-set with url string and type",
			in:   `background-image: image-set(url(https://example.invalid/a.png) 1x, 'https://example.invalid/b.png' 2x type('image/png'))`,
			want: `background-image: image-set(url("https://example.invalid/a.png") 1x, url("https://example.invalid/b.png") 2x type("image/png"))`,
		},
		{
			name: "type before resolution is normalized",
			in:   `background-image: image-set('https://example.invalid/a.png' type('image/png') 1x)`,
			want: `background-image: image-set(url("https://example.invalid/a.png") 1x type("image/png"))`,
		},
		{
			name: "candidate without descriptors",
			in:   `background-image: image-set('https://example.invalid/a.png')`,
			want: `background-image: image-set(url("https://example.invalid/a.png"))`,
		},
		{
			name: "border-image-source",
			in:   `border-image-source: url('https://example.invalid/a.png')`,
			want: `border-image-source: url("https://example.invalid/a.png")`,
		},
		{
			name: "list-style-image",
			in:   `list-style-image: image-set('https://example.invalid/a.png' 1x)`,
			want: `list-style-image: image-set(url("https://example.invalid/a.png") 1x)`,
		},
		{
			name: "border-image-source rejects a list",
			in:   `border-image-source: none, url('https://example.invalid/a.png')`,
			want: ``,
		},
		{
			name: "list-style-image rejects a list",
			in:   `list-style-image: url('https://example.invalid/a.png'), none`,
			want: ``,
		},
		{
			name: "vendor prefixed property",
			in:   `-webkit-background-image: url('https://example.invalid/a.png')`,
			want: `-webkit-background-image: url("https://example.invalid/a.png")`,
		},
		{
			name: "property name case",
			in:   `Background-Image: url('https://example.invalid/a.png')`,
			want: `Background-Image: url("https://example.invalid/a.png")`,
		},
		{
			name: "path case and query preserved",
			in:   `background-image: url('https://example.invalid/Path/To.PNG?Q=AbC&r=2')`,
			want: `background-image: url("https://example.invalid/Path/To.PNG?Q=AbC&r=2")`,
		},
		{
			name: "escape in unquoted url",
			in:   `background-image: url(https://example.invalid/a\)b.png)`,
			want: `background-image: url("https://example.invalid/a)b.png")`,
		},
		{
			name: "type string is not an address",
			in:   `background-image: image-set(url('https://example.invalid/a.png') 1x type('http://evil.invalid/not-checked'))`,
			want: `background-image: image-set(url("https://example.invalid/a.png") 1x type("http://evil.invalid/not-checked"))`,
		},
		{
			name: "important is stripped",
			in:   `background-image: url('https://example.invalid/a.png') !important`,
			want: `background-image: url("https://example.invalid/a.png")`,
		},
		{
			name: "whitespace around tokens",
			in:   "background-image:\timage-set( url('https://example.invalid/a.png')\n1x ,  'https://example.invalid/b.png'  2x )",
			want: `background-image: image-set(url("https://example.invalid/a.png") 1x, url("https://example.invalid/b.png") 2x)`,
		},
	}
	for _, tc := range tests {
		t.Run(tc.name, func(t *testing.T) {
			out := p.Sanitize(`<div style="` + tc.in + `">x</div>`)
			if got := cssImageURLsAttr(out, "div", "style"); got != tc.want {
				t.Fatalf("style = %q, want %q (output %q)", got, tc.want, out)
			}
		})
	}
}

func TestCSSImageURLsResolutions(t *testing.T) {
	p := newCSSImageURLsPolicy()
	tests := []struct {
		name string
		in   string
		want string
	}{
		{
			name: "distinct resolutions kept",
			in:   `background-image: image-set(url('https://example.invalid/a.png') 1x, url('https://example.invalid/b.png') 2x)`,
			want: `background-image: image-set(url("https://example.invalid/a.png") 1x, url("https://example.invalid/b.png") 2x)`,
		},
		{
			name: "1x and 96dpi are equivalent duplicates",
			in:   `background-image: image-set(url('https://example.invalid/a.png') 1x, url('https://example.invalid/b.png') 96dpi)`,
			want: ``,
		},
		{
			name: "1x and 1dppx are equivalent duplicates",
			in:   `background-image: image-set(url('https://example.invalid/a.png') 1.0x, url('https://example.invalid/b.png') 1dppx)`,
			want: ``,
		},
		{
			name: "96x and 2.54dpcm are equivalent duplicates",
			in:   `background-image: image-set(url('https://example.invalid/a.png') 96x, url('https://example.invalid/b.png') 2.54dpcm)`,
			want: ``,
		},
		{
			name: "missing resolution defaults to 1dppx",
			in:   `background-image: image-set(url('https://example.invalid/a.png'), url('https://example.invalid/b.png') 1x)`,
			want: ``,
		},
		{
			name: "192dpi is 2x and kept",
			in:   `background-image: image-set(url('https://example.invalid/a.png') 1x, url('https://example.invalid/b.png') 192dpi)`,
			want: `background-image: image-set(url("https://example.invalid/a.png") 1x, url("https://example.invalid/b.png") 192dpi)`,
		},
		{
			name: "typed and untyped candidates are distinct",
			in:   `background-image: image-set(url('https://example.invalid/a.png') 1x, url('https://example.invalid/b.png') 1x type('image/png'))`,
			want: `background-image: image-set(url("https://example.invalid/a.png") 1x, url("https://example.invalid/b.png") 1x type("image/png"))`,
		},
		{
			name: "different mime types are distinct",
			in:   `background-image: image-set(url('https://example.invalid/a.png') 1x type('image/png'), url('https://example.invalid/b.png') 1x type('image/jpeg'))`,
			want: `background-image: image-set(url("https://example.invalid/a.png") 1x type("image/png"), url("https://example.invalid/b.png") 1x type("image/jpeg"))`,
		},
		{
			name: "mime types compare ASCII case-insensitively",
			in:   `background-image: image-set(url('https://example.invalid/a.png') 1x type('image/png'), url('https://example.invalid/b.png') 1x type('IMAGE/PNG'))`,
			want: ``,
		},
		{
			name: "fractional resolution",
			in:   `background-image: image-set(url('https://example.invalid/a.png') 1.5x)`,
			want: `background-image: image-set(url("https://example.invalid/a.png") 1.5x)`,
		},
		{
			name: "leading dot resolution",
			in:   `background-image: image-set(url('https://example.invalid/a.png') .5x)`,
			want: `background-image: image-set(url("https://example.invalid/a.png") .5x)`,
		},
		{
			name: "plus sign resolution",
			in:   `background-image: image-set(url('https://example.invalid/a.png') +2x)`,
			want: `background-image: image-set(url("https://example.invalid/a.png") +2x)`,
		},
		{
			name: "unit case normalized",
			in:   `background-image: image-set(url('https://example.invalid/a.png') 2X)`,
			want: `background-image: image-set(url("https://example.invalid/a.png") 2x)`,
		},
		{
			name: "zero resolution rejected",
			in:   `background-image: image-set(url('https://example.invalid/a.png') 0x)`,
			want: ``,
		},
		{
			name: "zero fraction resolution rejected",
			in:   `background-image: image-set(url('https://example.invalid/a.png') 0.0dppx)`,
			want: ``,
		},
		{
			name: "negative resolution rejected",
			in:   `background-image: image-set(url('https://example.invalid/a.png') -1x)`,
			want: ``,
		},
		{
			name: "exponent resolution rejected",
			in:   `background-image: image-set(url('https://example.invalid/a.png') 1e2x)`,
			want: ``,
		},
		{
			name: "unknown unit rejected",
			in:   `background-image: image-set(url('https://example.invalid/a.png') 2px)`,
			want: ``,
		},
		{
			name: "bare number rejected",
			in:   `background-image: image-set(url('https://example.invalid/a.png') 2)`,
			want: ``,
		},
	}
	for _, tc := range tests {
		t.Run(tc.name, func(t *testing.T) {
			out := p.Sanitize(`<div style="` + tc.in + `">x</div>`)
			if got := cssImageURLsAttr(out, "div", "style"); got != tc.want {
				t.Fatalf("style = %q, want %q (output %q)", got, tc.want, out)
			}
		})
	}
}

func TestCSSImageURLsRejections(t *testing.T) {
	p := newCSSImageURLsPolicy()
	tests := []struct {
		name string
		in   string
	}{
		{"http scheme", `background-image: url('http://example.invalid/a.png')`},
		{"javascript scheme", `background-image: url('javascript:alert(1)')`},
		{"duplicate resolution descriptor", `background-image: image-set(url('https://example.invalid/a.png') 1x 2x)`},
		{"duplicate type descriptor", `background-image: image-set(url('https://example.invalid/a.png') type('image/png') type('image/jpeg'))`},
		{"unquoted type", `background-image: image-set(url('https://example.invalid/a.png') type(image/png))`},
		{"empty image-set", `background-image: image-set()`},
		{"trailing comma in image-set", `background-image: image-set(url('https://example.invalid/a.png') 1x,)`},
		{"leading comma in image-set", `background-image: image-set(, url('https://example.invalid/a.png') 1x)`},
		{"candidate without address", `background-image: image-set(1x)`},
		{"nested image-set", `background-image: image-set(image-set(url('https://example.invalid/a.png') 1x) 2x)`},
		{"var", `background-image: var(--img)`},
		{"other image function", `background-image: linear-gradient(red, blue)`},
		{"extra tokens", `background-image: url('https://example.invalid/a.png') junk`},
		{"trailing comma in layer list", `background-image: url('https://example.invalid/a.png'),`},
		{"empty layer", `background-image: url('https://example.invalid/a.png'), , none`},
		{"unclosed string", `background-image: url('https://example.invalid/a.png)`},
		{"unclosed function", `background-image: image-set(url('https://example.invalid/a.png') 1x`},
		{"bad escape in url", "background-image: url(https://example.invalid/a\\\n)"},
		{"bare control character", "background-image: \x01"},
		{"duplicate candidate same resolution", `background-image: image-set(url('https://example.invalid/a.png') 1x, url('https://example.invalid/b.png') 1x)`},
		{"none inside image-set", `background-image: image-set(none)`},
		{"resolution before address", `background-image: image-set(1x url('https://example.invalid/a.png'))`},
	}
	for _, tc := range tests {
		t.Run(tc.name, func(t *testing.T) {
			in := `<div style="color: red; ` + tc.in + `; color: blue">x</div>`
			out := p.Sanitize(in)
			got := cssImageURLsAttr(out, "div", "style")
			if strings.Contains(got, "background-image") {
				t.Fatalf("rejected declaration survived: style=%q output=%q", got, out)
			}
			if !strings.Contains(got, "color: red") {
				t.Fatalf("preceding declaration not kept: style=%q output=%q", got, out)
			}
		})
	}
}

func TestCSSImageURLsHTMLEntities(t *testing.T) {
	p := newCSSImageURLsPolicy()
	tests := []struct {
		name string
		in   string
		want string
	}{
		{
			name: "quotes from entities",
			in:   `<div style="background-image: url(&quot;https://example.invalid/a.png&quot;)">x</div>`,
			want: `background-image: url("https://example.invalid/a.png")`,
		},
		{
			name: "entity encoded scheme rejected",
			in:   `<div style="background-image: url(&quot;&#x6a;avascript:alert(1)&quot;)">x</div>`,
			want: ``,
		},
		{
			name: "entity encoded scheme allowed",
			in:   `<div style="background-image: url(&quot;&#x68;ttps://example.invalid/a.png&quot;)">x</div>`,
			want: `background-image: url("https://example.invalid/a.png")`,
		},
	}
	for _, tc := range tests {
		t.Run(tc.name, func(t *testing.T) {
			out := p.Sanitize(tc.in)
			if got := cssImageURLsAttr(out, "div", "style"); got != tc.want {
				t.Fatalf("style = %q, want %q (output %q)", got, tc.want, out)
			}
		})
	}
}

func TestCSSImageURLsSingleRejectedCandidate(t *testing.T) {
	p := newCSSImageURLsPolicy()
	// One rejected candidate removes the whole declaration, but the other
	// declarations of the same style attribute are kept.
	in := `<div style="color: red; background-image: image-set(url('https://example.invalid/ok.png') 1x, url('http://example.invalid/bad.png') 2x); list-style-image: none">x</div>`
	out := p.Sanitize(in)
	want := `color: red; list-style-image: none`
	if got := cssImageURLsAttr(out, "div", "style"); got != want {
		t.Fatalf("style = %q, want %q (output %q)", got, want, out)
	}
}

func TestCSSImageURLsLexicalRecovery(t *testing.T) {
	p := newCSSImageURLsPolicy()
	// An unclosed string is a lexical error: the declarations completed
	// before it are kept, the rest of the attribute is discarded.
	in := `<div style="color: red; background-image: url('https://example.invalid/a.png)">x</div>`
	out := p.Sanitize(in)
	want := `color: red`
	if got := cssImageURLsAttr(out, "div", "style"); got != want {
		t.Fatalf("style = %q, want %q (output %q)", got, want, out)
	}
}

func TestCSSImageURLsConsistentWithHTMLLinks(t *testing.T) {
	p := NewPolicy()
	p.AllowElements("div", "a")
	p.AllowAttrs("href").OnElements("a")
	p.AllowStyles("background-image").OnElements("div")
	p.AllowURLSchemes("https")
	p.AllowCSSImageURLs(true)

	in := `<a href="https://example.invalid/ok.png">ok</a>` +
		`<a href="http://example.invalid/no.png">no</a>` +
		`<div style="background-image: url('https://example.invalid/ok.png')">img</div>` +
		`<div style="background-image: url('http://example.invalid/no.png')">noimg</div>`
	out := p.Sanitize(in)

	if got := cssImageURLsAttr(out, "a", "href"); got != "https://example.invalid/ok.png" {
		t.Fatalf("https href = %q (output %q)", got, out)
	}
	if strings.Contains(out, "http://example.invalid/no.png") {
		t.Fatalf("http address survived in output %q", out)
	}
	// The same address reaches the same conclusion in HTML links and CSS
	// image candidates.
	divs := 0
	z := html.NewTokenizer(strings.NewReader(out))
	for {
		typ := z.Next()
		if typ == html.ErrorToken {
			break
		}
		if typ != html.StartTagToken && typ != html.SelfClosingTagToken {
			continue
		}
		token := z.Token()
		if token.Data != "div" {
			continue
		}
		divs++
		var style string
		for _, a := range token.Attr {
			if a.Key == "style" {
				style = a.Val
			}
		}
		switch divs {
		case 1:
			if style != `background-image: url("https://example.invalid/ok.png")` {
				t.Fatalf("https css image = %q (output %q)", style, out)
			}
		case 2:
			if style != "" {
				t.Fatalf("http css image survived = %q (output %q)", style, out)
			}
		}
	}
	if divs != 2 {
		t.Fatalf("expected 2 divs, got %d (output %q)", divs, out)
	}
}

func TestCSSImageURLsURLCallbackObservations(t *testing.T) {
	var seen []string
	p := NewPolicy()
	p.AllowElements("div", "a")
	p.AllowAttrs("href").OnElements("a")
	p.AllowStyles("background-image").OnElements("div")
	p.AllowURLSchemeWithCustomPolicy("https", func(u *url.URL) bool {
		seen = append(seen, u.String())
		return true
	})
	p.AllowCSSImageURLs(true)

	in := `<a href="https://example.invalid/link">x</a>` +
		`<div style="background-image: image-set(url('https://example.invalid/a.png') 1x, 'https://example.invalid/b.png' 2x type('image/png'))">y</div>`
	out := p.Sanitize(in)

	want := []string{
		"https://example.invalid/link",
		"https://example.invalid/a.png",
		"https://example.invalid/b.png",
	}
	if !reflect.DeepEqual(seen, want) {
		t.Fatalf("url policy saw %q, want %q", seen, want)
	}
	if !strings.Contains(out, "image-set") {
		t.Fatalf("image-set missing from output %q", out)
	}
}

func TestCSSImageURLsCallbackRewrite(t *testing.T) {
	var calls []string
	p := NewPolicy()
	p.AllowElements("div", "a")
	p.AllowAttrs("href").OnElements("a")
	p.AllowStyles("background-image").OnElements("div")
	p.AllowURLSchemeWithCustomPolicy("https", func(u *url.URL) bool {
		calls = append(calls, u.String())
		u.Host = "cdn.example.invalid"
		return true
	})
	p.AllowCSSImageURLs(true)

	in := `<a href="https://example.invalid/link">x</a>` +
		`<div style="background-image: image-set(url('https://example.invalid/a.png') 1x, 'https://example.invalid/b.png' 2x)">y</div>`
	out := p.Sanitize(in)

	if got := cssImageURLsAttr(out, "a", "href"); got != "https://cdn.example.invalid/link" {
		t.Fatalf("rewritten href = %q (output %q)", got, out)
	}
	wantStyle := `background-image: image-set(url("https://cdn.example.invalid/a.png") 1x, url("https://cdn.example.invalid/b.png") 2x)`
	if got := cssImageURLsAttr(out, "div", "style"); got != wantStyle {
		t.Fatalf("rewritten style = %q, want %q (output %q)", got, wantStyle, out)
	}
	wantCalls := []string{
		"https://example.invalid/link",
		"https://example.invalid/a.png",
		"https://example.invalid/b.png",
	}
	if !reflect.DeepEqual(calls, wantCalls) {
		t.Fatalf("url policy saw %q, want %q", calls, wantCalls)
	}

	// With a stateless and idempotent URL callback a second sanitize run
	// leaves structure and addresses unchanged.
	calls = nil
	if again := p.Sanitize(out); again != out {
		t.Fatalf("second sanitize changed the document:\nfirst:  %q\nsecond: %q", out, again)
	}
	wantCalls = []string{
		"https://cdn.example.invalid/link",
		"https://cdn.example.invalid/a.png",
		"https://cdn.example.invalid/b.png",
	}
	if !reflect.DeepEqual(calls, wantCalls) {
		t.Fatalf("second run url policy saw %q, want %q", calls, wantCalls)
	}
}

func TestCSSImageURLsCallbackSchemeRewrite(t *testing.T) {
	build := func(on bool) *Policy {
		p := NewPolicy()
		p.AllowElements("div", "a")
		p.AllowAttrs("href").OnElements("a")
		p.AllowStyles("background-image").OnElements("div")
		p.AllowURLSchemeWithCustomPolicy("https", func(u *url.URL) bool {
			u.Scheme = "javascript"
			return true
		})
		if on {
			p.AllowCSSImageURLs(true)
		}
		return p
	}
	in := `<a href="https://example.invalid/x">x</a>` +
		`<div style="background-image: url('https://example.invalid/a.png')">y</div>`

	// Enabled: a callback may not turn an allowed address into a disallowed
	// scheme, neither in CSS images nor in plain HTML URLs.
	out := build(true).Sanitize(in)
	if strings.Contains(out, "javascript") {
		t.Fatalf("callback escaped the scheme policy: %q", out)
	}
	if got := cssImageURLsAttr(out, "a", "href"); got != "" {
		t.Fatalf("href survived scheme rewrite: %q", got)
	}
	if got := cssImageURLsAttr(out, "div", "style"); got != "" {
		t.Fatalf("style survived scheme rewrite: %q", got)
	}

	// Disabled: the historical behaviour is preserved and the rewritten
	// URL is emitted without a second scheme check.
	out = build(false).Sanitize(in)
	if got := cssImageURLsAttr(out, "a", "href"); got != "javascript://example.invalid/x" {
		t.Fatalf("old mode href = %q (output %q)", got, out)
	}
	if got := cssImageURLsAttr(out, "div", "style"); got != `background-image: url('https://example.invalid/a.png')` {
		t.Fatalf("old mode style = %q (output %q)", got, out)
	}
}

func TestCSSImageURLsCallbackRelativeRewrite(t *testing.T) {
	build := func(relative bool) *Policy {
		p := NewPolicy()
		p.AllowElements("div")
		p.AllowStyles("background-image").OnElements("div")
		p.AllowURLSchemeWithCustomPolicy("https", func(u *url.URL) bool {
			u.Scheme = ""
			return true
		})
		if relative {
			p.AllowRelativeURLs(true)
		}
		p.AllowCSSImageURLs(true)
		return p
	}
	in := `<div style="background-image: url('https://example.invalid/a.png')">x</div>`

	// The callback turned the absolute URL into a relative one, which is
	// only permitted when relative URLs are allowed.
	if got := cssImageURLsAttr(build(false).Sanitize(in), "div", "style"); got != "" {
		t.Fatalf("relative rewrite accepted without AllowRelativeURLs: %q", got)
	}
	want := `background-image: url("//example.invalid/a.png")`
	if got := cssImageURLsAttr(build(true).Sanitize(in), "div", "style"); got != want {
		t.Fatalf("relative rewrite = %q, want %q", got, want)
	}
}

func TestCSSImageURLsModeSwitch(t *testing.T) {
	build := func(on bool) *Policy {
		p := NewPolicy()
		p.AllowElements("div")
		p.AllowStyles("background-image").OnElements("div")
		p.AllowURLSchemes("https")
		p.AllowCSSImageURLs(on)
		return p
	}
	on := build(true)
	off := build(false)
	toggled := build(true)
	toggled.AllowCSSImageURLs(false)

	imageSet := `<div style="background-image: image-set(url('https://example.invalid/a.png') 1x)">x</div>`
	if got := cssImageURLsAttr(on.Sanitize(imageSet), "div", "style"); got != `background-image: image-set(url("https://example.invalid/a.png") 1x)` {
		t.Fatalf("on: style = %q", got)
	}
	for name, p := range map[string]*Policy{"off": off, "toggled off": toggled} {
		if got := cssImageURLsAttr(p.Sanitize(imageSet), "div", "style"); got != "" {
			t.Fatalf("%s: image-set survived: %q", name, got)
		}
	}

	// In the old mode an http CSS image URL is kept verbatim, in the new
	// mode it is subject to the scheme policy and removed.
	httpURL := `<div style="background-image: url('http://example.invalid/a.png')">x</div>`
	if got := cssImageURLsAttr(on.Sanitize(httpURL), "div", "style"); got != "" {
		t.Fatalf("on: http image survived: %q", got)
	}
	if got := cssImageURLsAttr(off.Sanitize(httpURL), "div", "style"); got != `background-image: url('http://example.invalid/a.png')` {
		t.Fatalf("off: style = %q", got)
	}
}

func TestCSSImageURLsStylePolicies(t *testing.T) {
	t.Run("enum", func(t *testing.T) {
		p := NewPolicy()
		p.AllowElements("div")
		p.AllowStyles("list-style-image").MatchingEnum("none").OnElements("div")
		p.AllowURLSchemes("https")
		p.AllowCSSImageURLs(true)

		if got := cssImageURLsAttr(p.Sanitize(`<div style="list-style-image: none">x</div>`), "div", "style"); got != `list-style-image: none` {
			t.Fatalf("enum none = %q", got)
		}
		if got := cssImageURLsAttr(p.Sanitize(`<div style="list-style-image: url('https://example.invalid/a.png')">x</div>`), "div", "style"); got != "" {
			t.Fatalf("enum allowed url: %q", got)
		}
	})

	t.Run("handler receives normalized value with case preserved", func(t *testing.T) {
		var got string
		p := NewPolicy()
		p.AllowElements("div")
		p.AllowStyles("background-image").MatchingHandler(func(value string) bool {
			got = value
			return true
		}).OnElements("div")
		p.AllowURLSchemes("https")
		p.AllowCSSImageURLs(true)

		out := p.Sanitize(`<div style="background-image: URL('https://example.invalid/Path/To.PNG?Q=AbC')">x</div>`)
		want := `url("https://example.invalid/Path/To.PNG?Q=AbC")`
		if got != want {
			t.Fatalf("handler saw %q, want %q", got, want)
		}
		if style := cssImageURLsAttr(out, "div", "style"); style != `background-image: `+want {
			t.Fatalf("style = %q", style)
		}
	})

	t.Run("permissive handler cannot bypass url checks", func(t *testing.T) {
		p := NewPolicy()
		p.AllowElements("div")
		p.AllowStyles("background-image").MatchingHandler(func(string) bool {
			return true
		}).OnElements("div")
		p.AllowURLSchemes("https")
		p.AllowCSSImageURLs(true)

		if got := cssImageURLsAttr(p.Sanitize(`<div style="background-image: url('http://example.invalid/a.png')">x</div>`), "div", "style"); got != "" {
			t.Fatalf("handler bypassed the url check: %q", got)
		}
	})

	t.Run("regexp matches normalized value", func(t *testing.T) {
		p := NewPolicy()
		p.AllowElements("div")
		p.AllowStyles("border-image-source").Matching(
			regexp.MustCompile(`^url\("https://example\.invalid/`),
		).OnElements("div")
		p.AllowURLSchemes("https")
		p.AllowCSSImageURLs(true)

		if got := cssImageURLsAttr(p.Sanitize(`<div style="border-image-source: url('https://example.invalid/a.png')">x</div>`), "div", "style"); got != `border-image-source: url("https://example.invalid/a.png")` {
			t.Fatalf("regexp match = %q", got)
		}
		if got := cssImageURLsAttr(p.Sanitize(`<div style="border-image-source: url('https://other.invalid/a.png')">x</div>`), "div", "style"); got != "" {
			t.Fatalf("regexp should have rejected: %q", got)
		}
	})

	t.Run("element scoping", func(t *testing.T) {
		p := NewPolicy()
		p.AllowElements("div", "span")
		p.AllowStyles("background-image").OnElements("span")
		p.AllowURLSchemes("https")
		p.AllowCSSImageURLs(true)

		if got := cssImageURLsAttr(p.Sanitize(`<span style="background-image: url('https://example.invalid/a.png')">x</span>`), "span", "style"); got != `background-image: url("https://example.invalid/a.png")` {
			t.Fatalf("span style = %q", got)
		}
		if got := cssImageURLsAttr(p.Sanitize(`<div style="background-image: url('https://example.invalid/a.png')">x</div>`), "div", "style"); got != "" {
			t.Fatalf("div style = %q", got)
		}
	})

	t.Run("global styles", func(t *testing.T) {
		p := NewPolicy()
		p.AllowElements("div")
		p.AllowStyles("background-image").Globally()
		p.AllowURLSchemes("https")
		p.AllowCSSImageURLs(true)

		if got := cssImageURLsAttr(p.Sanitize(`<div style="background-image: image-set(url('https://example.invalid/a.png') 1x)">x</div>`), "div", "style"); got != `background-image: image-set(url("https://example.invalid/a.png") 1x)` {
			t.Fatalf("global style = %q", got)
		}
	})

	t.Run("element matching", func(t *testing.T) {
		p := NewPolicy()
		p.AllowElementsMatching(regexp.MustCompile(`^custom-`))
		p.AllowStyles("background-image").OnElementsMatching(regexp.MustCompile(`^custom-`))
		p.AllowURLSchemes("https")
		p.AllowCSSImageURLs(true)

		out := p.Sanitize(`<custom-card style="background-image: url('https://example.invalid/a.png')">x</custom-card>`)
		if got := cssImageURLsAttr(out, "custom-card", "style"); got != `background-image: url("https://example.invalid/a.png")` {
			t.Fatalf("element matching style = %q (output %q)", got, out)
		}
	})
}

func TestCSSImageURLsRequireAllowStyles(t *testing.T) {
	// AllowCSSImageURLs does not authorize style attributes by itself.
	p := NewPolicy()
	p.AllowElements("div")
	p.AllowURLSchemes("https")
	p.AllowCSSImageURLs(true)

	out := p.Sanitize(`<div style="background-image: url('https://example.invalid/a.png')">x</div>`)
	if got := cssImageURLsAttr(out, "div", "style"); got != "" {
		t.Fatalf("style attribute kept without AllowStyles: %q", got)
	}
}

func TestCSSImageURLsRelativeURLs(t *testing.T) {
	build := func(relative bool) *Policy {
		p := NewPolicy()
		p.AllowElements("div")
		p.AllowStyles("background-image").OnElements("div")
		p.AllowURLSchemes("https")
		if relative {
			p.AllowRelativeURLs(true)
		}
		p.AllowCSSImageURLs(true)
		return p
	}
	in := `<div style="background-image: url('/images/a.png')">x</div>`
	if got := cssImageURLsAttr(build(true).Sanitize(in), "div", "style"); got != `background-image: url("/images/a.png")` {
		t.Fatalf("relative url = %q", got)
	}
	if got := cssImageURLsAttr(build(false).Sanitize(in), "div", "style"); got != "" {
		t.Fatalf("relative url survived without AllowRelativeURLs: %q", got)
	}
}

func TestCSSImageURLsAPIs(t *testing.T) {
	in := `<div style="background-image: image-set(url('https://example.invalid/a.png') 1x, 'https://example.invalid/b.png' 2x type('image/png'))">x</div>`
	want := `background-image: image-set(url("https://example.invalid/a.png") 1x, url("https://example.invalid/b.png") 2x type("image/png"))`

	p := newCSSImageURLsPolicy()
	fromString := p.Sanitize(in)
	fromBytes := p.SanitizeBytes([]byte(in))
	fromReader := p.SanitizeReader(strings.NewReader(in))

	if got := cssImageURLsAttr(fromString, "div", "style"); got != want {
		t.Fatalf("Sanitize style = %q, want %q", got, want)
	}
	if got := cssImageURLsAttr(string(fromBytes), "div", "style"); got != want {
		t.Fatalf("SanitizeBytes style = %q, want %q", got, want)
	}
	if got := cssImageURLsAttr(fromReader.String(), "div", "style"); got != want {
		t.Fatalf("SanitizeReader style = %q, want %q", got, want)
	}
	if string(fromBytes) != fromString || fromReader.String() != fromString {
		t.Fatalf("API outputs differ: %q %q %q", fromString, fromBytes, fromReader.String())
	}
}

func TestCSSImageURLsIdempotent(t *testing.T) {
	p := newCSSImageURLsPolicy()
	in := `<div style="color: red; background-image: image-set(url('https://example.invalid/a,b.png') 1x type('image/png'), 'https://example.invalid/c.png' 2x), none; list-style-image: url('https://example.invalid/dot.png')">x</div>`
	first := p.Sanitize(in)
	second := p.Sanitize(first)
	if first != second {
		t.Fatalf("not idempotent:\nfirst:  %q\nsecond: %q", first, second)
	}
	want := `color: red; background-image: image-set(url("https://example.invalid/a,b.png") 1x type("image/png"), url("https://example.invalid/c.png") 2x), none; list-style-image: url("https://example.invalid/dot.png")`
	if got := cssImageURLsAttr(first, "div", "style"); got != want {
		t.Fatalf("style = %q, want %q", got, want)
	}
}

func TestCSSImageURLsEscapedQuoteInAddress(t *testing.T) {
	p := NewPolicy()
	p.AllowElements("div")
	p.AllowStyles("background-image").OnElements("div")
	p.AllowRelativeURLs(true)
	p.AllowCSSImageURLs(true)

	// The CSS escape \22 is a double quote inside the address; it is
	// written back escaped so that the CSS string stays valid.
	in := `<div style="background-image: url('/a.png?q=\22 x')">x</div>`
	first := p.Sanitize(in)
	want := `background-image: url("/a.png?q=\"x")`
	if got := cssImageURLsAttr(first, "div", "style"); got != want {
		t.Fatalf("style = %q, want %q (output %q)", got, want, first)
	}
	if second := p.Sanitize(first); second != first {
		t.Fatalf("not idempotent:\nfirst:  %q\nsecond: %q", first, second)
	}
}
