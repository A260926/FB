package main

import (
	"bytes"
	"fmt"

	"github.com/gorilla/securecookie"
)

type record struct{ Theme string }

func main() {
	first := securecookie.New(bytes.Repeat([]byte{1}, 32), nil).SetSerializer(securecookie.JSONEncoder{})
	second := securecookie.New(bytes.Repeat([]byte{2}, 32), nil).SetSerializer(securecookie.JSONEncoder{})
	value, err := second.Encode("demo", record{Theme: "violet"})
	if err != nil {
		panic(err)
	}
	var got record
	if err := securecookie.DecodeMulti("demo", value, &got, first, second); err != nil || got.Theme != "violet" {
		panic("codec result")
	}
	fmt.Println("BASELINE_SECURECOOKIE fallback=second theme=violet")
}
