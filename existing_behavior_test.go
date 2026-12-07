package jet

import (
	"bytes"
	"strings"
	"testing"
)

func TestExistingExecution(t *testing.T) {
	l := NewInMemLoader()
	l.Set("base", `<head></head><body>{{yield main()}}</body>`)
	l.Set("card", `{{tick()}}<p>{{.Name}}</p>`)
	l.Set("page", `{{extends "base"}}{{block main()}}{{include "card"}}{{try}}discard{{missing}}{{catch}}fallback{{end}}{{end}}`)
	l.Set("broken", `prefix{{missing}}`)
	s := NewSet(l)
	calls := 0
	vars := VarMap{}.Set("tick", func() string { calls++; return "once" })
	tpl, err := s.GetTemplate("page")
	if err != nil {
		t.Fatal(err)
	}
	var out bytes.Buffer
	if err = tpl.Execute(&out, vars, map[string]string{"Name": "<x>"}); err != nil {
		t.Fatal(err)
	}
	want := `<head></head><body>once<p>&lt;x&gt;</p>fallback</body>`
	if out.String() != want || calls != 1 {
		t.Fatalf("out=%q calls=%d", out.String(), calls)
	}
	t.Log("existing extends/include/yield + escaping + try discard: " + out.String())
	l.Set("side", `{{try}}{{tick()}}{{missing}}{{catch}}ok{{end}}`)
	side, err := s.GetTemplate("side")
	if err != nil {
		t.Fatal(err)
	}
	out.Reset()
	if err = side.Execute(&out, vars, nil); err != nil {
		t.Fatal(err)
	}
	if out.String() != "ok" || calls != 2 {
		t.Fatalf("out=%q calls=%d", out.String(), calls)
	}
	t.Log("existing try discards bytes but keeps Go function side effects: calls=2")
	broken, err := s.GetTemplate("broken")
	if err != nil {
		t.Fatal(err)
	}
	out.Reset()
	err = broken.Execute(&out, nil, nil)
	if err == nil || !strings.Contains(err.Error(), "missing") || out.String() != "prefix" {
		t.Fatalf("out=%q err=%v", out.String(), err)
	}
	t.Log("existing Execute exposes prefix on runtime error: prefix")
	out.Reset()
	if err = tpl.Execute(&out, vars, map[string]string{"Name": "<x>"}); err != nil || out.String() != want || calls != 3 {
		t.Fatalf("reuse out=%q calls=%d err=%v", out.String(), calls, err)
	}
	t.Log("existing same cached template reusable after error")
}
