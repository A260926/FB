package fir

import (
	"bytes"
	"fmt"
	"net/http"
	"slices"

	"github.com/goccy/go-json"
	"golang.org/x/net/html"
)

// NavigationRegion opts a route in to partial page navigation for the named
// region. A page marks the unique region root element with
// data-fir-navigation="<name>". A GET carrying X-FIR-MODE: navigation and
// X-FIR-NAVIGATION: <name> is still rendered through the route's OnLoad
// handler, but the response becomes a JSON payload of the shape
// {region, title, html} instead of the full page.
func NavigationRegion(name string) RouteOption {
	return func(opt *routeOpt) {
		if name == "" {
			panic("fir: NavigationRegion name cannot be empty")
		}
		if !slices.Contains(opt.navigationRegions, name) {
			opt.navigationRegions = append(opt.navigationRegions, name)
		}
	}
}

// navigationPayload is the JSON body returned for a navigation mode GET.
type navigationPayload struct {
	Region string `json:"region"`
	Title  string `json:"title"`
	HTML   string `json:"html"`
}

// navResponseWriter buffers the normal OnLoad rendering so the region root can
// be extracted. Redirects (3xx) are streamed straight through: the browser
// client follows them with fetch and decides, based on the final URL, whether
// the response still belongs to the region.
type navResponseWriter struct {
	http.ResponseWriter
	buf         bytes.Buffer
	passthrough bool
}

func (w *navResponseWriter) WriteHeader(code int) {
	if code >= 300 && code < 400 {
		w.passthrough = true
		w.ResponseWriter.WriteHeader(code)
		return
	}
	// success/error rendering keeps buffering; the real status is decided when
	// the navigation payload (or a navigation error) is written.
}

func (w *navResponseWriter) Write(b []byte) (int, error) {
	if w.passthrough {
		return w.ResponseWriter.Write(b)
	}
	return w.buf.Write(b)
}

// serveNavigation renders the route through its normal OnLoad path and returns
// the named region as a JSON payload. It never falls back to full page HTML:
// an undeclared region, a missing region or a duplicated region are all non-2xx
// responses.
func (rt *route) serveNavigation(ctx RouteContext) {
	region := ctx.request.Header.Get("X-FIR-NAVIGATION")
	if !slices.Contains(rt.navigationRegions, region) {
		http.Error(ctx.response, fmt.Sprintf("navigation region %q is not enabled", region), http.StatusBadRequest)
		return
	}

	rw := &navResponseWriter{ResponseWriter: ctx.response}
	navCtx := ctx
	navCtx.response = rw
	handleOnLoadResult(rt.onLoad(navCtx), nil, navCtx)

	// 3xx redirects have already been written to the real response writer.
	if rw.passthrough {
		return
	}

	doc, err := html.Parse(bytes.NewReader(rw.buf.Bytes()))
	if err != nil {
		http.Error(ctx.response, "failed to parse rendered page", http.StatusInternalServerError)
		return
	}

	var matches []*html.Node
	collectRegionNodes(doc, region, &matches)
	switch {
	case len(matches) == 0:
		http.Error(ctx.response, fmt.Sprintf("navigation region %q not found", region), http.StatusNotFound)
		return
	case len(matches) > 1:
		http.Error(ctx.response, fmt.Sprintf("navigation region %q is rendered %d times, expected exactly once", region, len(matches)), http.StatusConflict)
		return
	}

	var htmlBuf bytes.Buffer
	if err := html.Render(&htmlBuf, matches[0]); err != nil {
		http.Error(ctx.response, "failed to render navigation region", http.StatusInternalServerError)
		return
	}

	payload, err := json.Marshal(navigationPayload{
		Region: region,
		Title:  findDocumentTitle(doc),
		HTML:   htmlBuf.String(),
	})
	if err != nil {
		http.Error(ctx.response, "failed to encode navigation payload", http.StatusInternalServerError)
		return
	}

	header := rw.Header()
	header.Del("Content-Type")
	header.Del("Content-Length")
	header.Set("Content-Type", "application/json; charset=utf-8")
	ctx.response.WriteHeader(http.StatusOK)
	ctx.response.Write(payload)
}

func collectRegionNodes(node *html.Node, region string, matches *[]*html.Node) {
	if node == nil {
		return
	}
	if node.Type == html.ElementNode && getAttr(node, "data-fir-navigation") == region {
		*matches = append(*matches, node)
	}
	for child := node.FirstChild; child != nil; child = child.NextSibling {
		collectRegionNodes(child, region, matches)
	}
}

func findDocumentTitle(node *html.Node) string {
	if node == nil {
		return ""
	}
	if node.Type == html.ElementNode && node.Data == "title" && node.FirstChild != nil {
		return node.FirstChild.Data
	}
	for child := node.FirstChild; child != nil; child = child.NextSibling {
		if title := findDocumentTitle(child); title != "" {
			return title
		}
	}
	return ""
}
