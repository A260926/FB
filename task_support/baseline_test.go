package tasksupport

import (
	"bytes"
	"testing"

	"github.com/tyler-sommer/stick"
	"github.com/tyler-sommer/stick/twig"
)

func TestBaseline(t *testing.T) {
	loader := &stick.MemoryLoader{Templates: map[string]string{
		"page.html.twig": `{% for node in nodes if node.show %}{{loop.index}}/{{loop.length}}:{{node.name}};{% else %}empty{% endfor %}`,
		"tree.txt.twig":  `{% macro branch(nodes) %}{% for node in nodes %}[{{node.name}}{% if node.children %}{{_self.branch(node.children)}}{% endif %}]{% endfor %}{% endmacro %}{{_self.branch(nodes)}}`,
	}}
	nodes := []stick.Value{
		map[string]stick.Value{"name": "hidden", "show": false},
		map[string]stick.Value{"name": "<B>", "show": true},
		map[string]stick.Value{"name": "C", "show": true},
	}
	env := stick.New(loader)
	if err := env.Register(twig.NewAutoEscapeExtension()); err != nil {
		t.Fatal(err)
	}
	var out bytes.Buffer
	if err := env.Execute("page.html.twig", &out, map[string]stick.Value{"nodes": nodes}); err != nil {
		t.Fatal(err)
	}
	if got := out.String(); got != "2/3:&lt;B&gt;;3/3:C;" {
		t.Fatalf("normal filtered output: %q", got)
	}
	t.Log("BASELINE_REAL_EXECUTE_FILTER_AND_HTML_ESCAPE_OK")
	out.Reset()
	if err := env.Execute("page.html.twig", &out, map[string]stick.Value{"nodes": nodes[:1]}); err != nil {
		t.Fatal(err)
	}
	if got := out.String(); got != "" {
		t.Fatalf("ordinary for-if changed: %q", got)
	}
	t.Log("BASELINE_FOR_IF_USES_RAW_LENGTH_AND_RAW_EMPTYNESS")
	plain := stick.New(loader)
	tree := []stick.Value{map[string]stick.Value{"name": "A", "children": []stick.Value{map[string]stick.Value{"name": "B"}}}, map[string]stick.Value{"name": "C"}}
	out.Reset()
	if err := plain.Execute("tree.txt.twig", &out, map[string]stick.Value{"nodes": tree}); err != nil {
		t.Fatal(err)
	}
	if got := out.String(); got != "[A[B]][C]" {
		t.Fatalf("existing macro recursion: %q", got)
	}
	t.Log("BASELINE_EXISTING_MACRO_TREE_RENDERING_OK")
}
