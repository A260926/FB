package baselinechecks

import (
	"embed"
	"fmt"
	pongo2 "github.com/flosch/pongo2/v7"
	"io/fs"
	"strings"
	"sync"
	"testing"
)

//go:embed testdata/*.html
var templates embed.FS

func templateSet(t *testing.T, prefix string) *pongo2.TemplateSet {
	t.Helper()
	input, err := fs.Sub(templates, "testdata")
	if err != nil {
		t.Fatal(err)
	}
	set := pongo2.NewSet("page-"+prefix, pongo2.NewFSLoader(input))
	err = set.RegisterFilter("money", func(in, param *pongo2.Value) (*pongo2.Value, error) {
		return pongo2.AsValue(prefix + ":" + in.String()), nil
	})
	if err != nil {
		t.Fatal(err)
	}
	return set
}
func TestExistingCachedInheritanceAndInclude(t *testing.T) {
	set := templateSet(t, "USD")
	page, err := set.FromCache("page.html")
	if err != nil {
		t.Fatal(err)
	}
	same, err := set.FromCache("page.html")
	if err != nil || page != same {
		t.Fatal("cache identity", err)
	}
	got, err := page.Execute(pongo2.Context{"title": "<A>", "part": "rows.html"})
	if err != nil {
		t.Fatal(err)
	}
	want := "<main><b>USD:&lt;A&gt;</b>|fallback|private</main>"
	if strings.TrimSpace(got) != want {
		t.Fatalf("got %q want %q", got, want)
	}
	t.Log("PASS cached inheritance dynamic-include only and HTML escaping")
}
func TestExistingTemplateSetFiltersAndMacro(t *testing.T) {
	for _, prefix := range []string{"USD", "EUR"} {
		set := templateSet(t, prefix)
		page, err := set.FromFile("macro.html")
		if err != nil {
			t.Fatal(err)
		}
		got, err := page.Execute(pongo2.Context{"title": "<A>"})
		if err != nil {
			t.Fatal(err)
		}
		if strings.TrimSpace(got) != "<i>"+prefix+":&lt;A&gt;</i>" {
			t.Fatalf("%s got %q", prefix, got)
		}
	}
	t.Log("PASS existing per-set filter isolation and macro rendering")
}
func TestExistingConcurrentCachedRendering(t *testing.T) {
	set := templateSet(t, "BASE")
	page, err := set.FromCache("page.html")
	if err != nil {
		t.Fatal(err)
	}
	var wait sync.WaitGroup
	for i := 0; i < 16; i++ {
		wait.Add(1)
		go func(i int) {
			defer wait.Done()
			title := fmt.Sprintf("item%d", i)
			got, err := page.Execute(pongo2.Context{"title": title, "part": "rows.html"})
			if err != nil || !strings.Contains(got, "<b>BASE:"+title+"</b>") {
				t.Errorf("request %d: %q %v", i, got, err)
			}
		}(i)
	}
	wait.Wait()
	t.Log("PASS concurrent cached template requests remain data-isolated")
}
