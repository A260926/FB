package main

import (
	"fmt"
	"os"
	"path/filepath"

	"github.com/cyphar/filepath-securejoin"
)

func main() {
	root, err := os.MkdirTemp("", "scan-root-")
	if err != nil {
		panic(err)
	}
	defer os.RemoveAll(root)
	expected := filepath.Join(root, "sample.txt")
	if err := os.WriteFile(expected, []byte("audit"), 0600); err != nil {
		panic(err)
	}
	selected, err := securejoin.SecureJoin(root, "sample.txt")
	if err != nil || selected != expected {
		panic("ordinary scoped path")
	}
	fence, err := os.OpenRoot(root)
	if err != nil {
		panic(err)
	}
	defer fence.Close()
	payload, err := fence.ReadFile("sample.txt")
	if err != nil || string(payload) != "audit" {
		panic("ordinary scoped content")
	}
	fmt.Println("BASELINE_SECUREJOIN root=opened content=audit")
}
