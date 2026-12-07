// Command components demonstrates the Amber component extension: a recursive
// directory-tree component (runtime self recursion with a terminating
// condition) together with a shell component that exposes a named content
// slot filled by its caller.
//
// Run it from the repository root with:
//
//	go run ./examples/components
//
// It prints the rendered tree and ends with AMBER_COMPONENT_EXAMPLE=ok.
package main

import (
	"bytes"
	"fmt"
	"os"

	"github.com/eknkc/amber"
)

// treeAmber renders a directory tree.
//
//   - dir-tree recurses over runtime data; the "if $node.Children" condition
//     terminates the recursion, the compiler never expands it.
//   - dir-shell is the reusable "shell" component: it renders the surrounding
//     markup and delegates the per-node content to the named "node-body" slot
//     via "yield node-body($dir)".
//   - The fill block is written by dir-tree (the caller of dir-shell) and
//     captures its lexical environment; the slot parameter $n is bound to
//     the yield argument on every invocation.
const treeAmber = `!!! 5
mixin dir-shell($dir)
  span.shell
    yield node-body($dir)
mixin dir-tree($nodes)
  ul.tree
    each $node in $nodes
      li.tree-node
        +dir-shell($node)
          fill node-body($n)
            span.dir-name #{$n.Name}
            each $file in $n.Files
              span.file #{$file}
        if $node.Children
          +dir-tree($node.Children)
+dir-tree(Root)
`

// dirData is the runtime directory tree fed to the template.
var dirData = map[string]interface{}{
	"Root": []interface{}{
		map[string]interface{}{
			"Name":  "project",
			"Files": []interface{}{"go.mod", "main.go"},
			"Children": []interface{}{
				map[string]interface{}{
					"Name":     "internal",
					"Files":    []interface{}{"server.go"},
					"Children": []interface{}{},
				},
			},
		},
		map[string]interface{}{
			"Name":     "docs",
			"Files":    []interface{}{"README.md"},
			"Children": []interface{}{},
		},
	},
}

func main() {
	compiler := amber.New()
	compiler.PrettyPrint = false
	// Keep the demonstration well within the default active-layer limit.
	compiler.MixinDepthLimit = 0

	if err := compiler.Parse(treeAmber); err != nil {
		fmt.Fprintln(os.Stderr, "parse error:", err)
		os.Exit(1)
	}

	tpl, err := compiler.Compile()
	if err != nil {
		fmt.Fprintln(os.Stderr, "compile error:", err)
		os.Exit(1)
	}

	var rendered bytes.Buffer
	if err := tpl.Execute(&rendered, dirData); err != nil {
		fmt.Fprintln(os.Stderr, "execute error:", err)
		os.Exit(1)
	}

	fmt.Println("Rendered directory tree with component slots:")
	fmt.Println(rendered.String())
	fmt.Println("AMBER_COMPONENT_EXAMPLE=ok")
}
