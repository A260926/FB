// Command gap observes the initial recursive-loop capability gap.
package main

import (
	"bytes"
	"fmt"
	"github.com/tyler-sommer/stick"
	"github.com/tyler-sommer/stick/parse"
	"os"
	"strings"
)

func main() {
	if _, err := parse.Parse(`{% for node in nodes recursive %}{{node.name}}{% endfor %}`); err == nil {
		fmt.Fprintln(os.Stderr, "recursive syntax is already accepted")
		os.Exit(1)
	} else {
		fmt.Printf("TARGET_RECURSIVE_SYNTAX_ABSENT: %v\n", err)
	}
	var out bytes.Buffer
	nodes := []stick.Value{map[string]stick.Value{"name": "A", "children": []stick.Value{}}}
	err := stick.New(nil).Execute(`{% for node in nodes %}{{loop(node.children)}}{% endfor %}`, &out, map[string]stick.Value{"nodes": nodes})
	if err == nil || !strings.Contains(err.Error(), "loop") {
		fmt.Fprintf(os.Stderr, "expected loop-call gap, got %v\n", err)
		os.Exit(1)
	}
	fmt.Printf("TARGET_LOOP_VALUE_NOT_CALLABLE: %v\n", err)
}
