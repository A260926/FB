package main

import (
	"fmt"
	"strings"

	"github.com/google/go-containerregistry/pkg/name"
)

func main() {
	digest := "sha256:" + strings.Repeat("2", 64)
	a, err := name.NewDigest("example.invalid/team/viewer@"+digest, name.StrictValidation)
	if err != nil {
		panic(err)
	}
	tag, err := name.NewTag("example.invalid/team/viewer:stable", name.StrictValidation)
	if err != nil || a.Context().Name() != tag.Context().Name() || a.Identifier() != digest {
		panic("image reference")
	}
	fmt.Println("BASELINE_IMAGE repository=example.invalid/team/viewer digest=sha256")
}
