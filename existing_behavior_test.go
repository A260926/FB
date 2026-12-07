package raymond_test

import (
 "strings"
 "testing"

 "github.com/aymerick/raymond"
)

func TestExistingNestedPage(t *testing.T) {
 tpl := raymond.MustParse(`{{#each rows as |row idx|}}[{{idx}}/{{@index}}:{{row.label}}:{{> badge}}]{{/each}}`)
 tpl.RegisterPartialTemplate("badge", raymond.MustParse(`{{../title}}`))
 data := map[string]interface{}{"title":"ROOT", "rows": []map[string]string{{"label":"<A>"},{"label":"B"}}}
 got, err := tpl.Exec(data)
 want := `[0/0:&lt;A&gt;:ROOT][1/1:B:ROOT]`
 if err != nil || got != want {t.Fatalf("got %q err=%v want %q", got, err, want)}
 t.Logf("NESTED_PAGE_OK %s", got)
}

func TestExistingCaptureHelper(t *testing.T) {
 tpl := raymond.MustParse(`X{{#wrap}}<{{title}}>{{/wrap}}Y`)
 calls := 0
 tpl.RegisterHelper("wrap", func(o *raymond.Options) raymond.SafeString {
  calls++
  return raymond.SafeString("(" + o.Fn() + ")")
 })
 got, err := tpl.Exec(map[string]string{"title":"<tag>"})
 if err != nil || got != `X(<&lt;tag&gt;>)Y` || calls != 1 {t.Fatalf("got %q err=%v calls=%d", got, err, calls)}
 t.Logf("CAPTURE_HELPER_OK calls=%d output=%s", calls, got)
}

func TestExistingWholeRenderFailure(t *testing.T) {
 tpl := raymond.MustParse(`prefix{{> missing}}suffix`)
 got, err := tpl.Exec(nil)
 if err == nil || got != "" || !strings.Contains(err.Error(), "Partial not found: missing") {
  t.Fatalf("got %q err=%v", got, err)
 }
 t.Logf("WHOLE_RENDER_ERROR_OK result=%q error=%v", got, err)
}
