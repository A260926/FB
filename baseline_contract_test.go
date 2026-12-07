package jet

import (
	"bytes"
	"reflect"
	"testing"
)

func TestBaseline(t *testing.T) {
	loader := NewInMemLoader()
	loader.Set("lib.jet", `{{block card(title, subtitle="sub")}}<b>{{title}}|{{subtitle}}</b>{{end}}`)
	loader.Set("page.jet", `{{import "lib.jet"}}{{yield card(title=title)}}`)
	set := NewSet(loader)
	template, err := set.GetTemplate("page.jet")
	if err != nil {
		t.Fatal(err)
	}
	var out bytes.Buffer
	if err = template.Execute(&out, make(VarMap).Set("title", "<hello>"), nil); err != nil {
		t.Fatal(err)
	}
	if out.String() != "<b>&lt;hello&gt;|sub</b>" {
		t.Fatalf("render %q", out.String())
	}
	loader.Set("loose.jet", `{{import "lib.jet"}}{{yield card(extra="accepted")}}`)
	loose, err := set.GetTemplate("loose.jet")
	if err != nil {
		t.Fatal(err)
	}
	out.Reset()
	if err = loose.Execute(&out, nil, nil); err != nil {
		t.Fatal(err)
	}
	if out.String() != "<b>false|sub</b>" {
		t.Fatalf("legacy missing/extra behavior %q", out.String())
	}
	// Type identity is observed without requiring a not-yet-existing strict option.
	if reflect.TypeOf(set).String() != "*jet.Set" {
		t.Fatal("unexpected set type")
	}
	t.Log("BASELINE imported_block=ok named_argument=ok default=ok html_escape=ok legacy_missing=false legacy_extra=accepted")
}
