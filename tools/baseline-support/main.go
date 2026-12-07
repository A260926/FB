package main

import (
	"fmt"
	form "github.com/go-playground/form/v4"
	"net/http"
	"net/http/httptest"
	"net/url"
	"reflect"
	"strings"
)

type Canvas struct {
	Width int `form:"width"`
}
type Page struct {
	Title  string  `form:"title"`
	Canvas *Canvas `form:"canvas"`
}
type Request struct {
	Pages []Page   `form:"pages"`
	Tags  []string `form:"tags"`
}

func must(ok bool, why string) {
	if !ok {
		panic(why)
	}
}
func main() {
	d := form.NewDecoder()
	handler := http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		if err := r.ParseForm(); err != nil {
			panic(err)
		}
		var dst Request
		if err := d.Decode(&dst, r.PostForm); err != nil {
			panic(err)
		}
		must(len(dst.Pages) == 3, "sparse row count")
		must(dst.Pages[0].Canvas.Width == 640 && dst.Pages[1].Canvas == nil && dst.Pages[2].Canvas.Width == 800, "nested pointer and row positions")
		must(reflect.DeepEqual(dst.Tags, []string{"a", "b"}), "repeated scalar slice")
		fmt.Fprintf(w, "%s|%d|%s|%d", dst.Pages[0].Title, len(dst.Pages), dst.Pages[2].Title, dst.Pages[2].Canvas.Width)
	})
	values := url.Values{"pages[0].title": {"Alpha"}, "pages[0].canvas.width": {"640"}, "pages[2].title": {"Gamma"}, "pages[2].canvas.width": {"800"}, "tags": {"a", "b"}}
	req := httptest.NewRequest("POST", "/preview", strings.NewReader(values.Encode()))
	req.Header.Set("Content-Type", "application/x-www-form-urlencoded")
	rec := httptest.NewRecorder()
	handler.ServeHTTP(rec, req)
	must(rec.Code == 200 && rec.Body.String() == "Alpha|3|Gamma|800", "HTTP binding response")
	fmt.Println("HTTP indexed nested form -> Alpha|3|Gamma|800")
	var bad Request
	err := d.Decode(&bad, url.Values{"pages[1].title": {"Bad"}, "pages[1].canvas.width": {"no-number"}})
	errs, ok := err.(form.DecodeErrors)
	must(ok && errs["pages[1].canvas.width"] != nil, "logical indexed conversion error")
	must(len(bad.Pages) == 2 && bad.Pages[1].Title == "Bad" && bad.Pages[1].Canvas == nil, "existing partial success")
	fmt.Println("ERROR pages[1].canvas.width; successful sibling title retained")
	var after Request
	must(d.Decode(&after, url.Values{"pages[0].title": {"Retry"}}) == nil && after.Pages[0].Title == "Retry", "decoder reuse")
	fmt.Println("REUSE same Decoder after error -> Retry")
	type Marked struct {
		Pages []Page `form:"pages,columnar"`
	}
	var current Marked
	must(d.Decode(&current, url.Values{"pages.title": {"A", "B"}, "pages.canvas.width": {"640", "800"}}) == nil, "current column input")
	must(current.Pages == nil, "new columnar behavior must be absent in baseline")
	fmt.Println("CURRENT columnar tag ignored; unindexed columns leave Pages nil")
	fmt.Println("BASELINE CHECK PASS")
}
