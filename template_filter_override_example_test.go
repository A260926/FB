package pongo2

import "fmt"

// ExampleTemplate_ExecuteWithFilters shows one compiled page serving two
// requests that pass in different money implementations. The TemplateSet
// registry and the cached template are never touched, and the mapping is
// snapshotted on entry so a filter that mutates the caller's map cannot change
// the bindings used later in the same render (header vs. footer, includes,
// macros, block.Super).
func ExampleTemplate_ExecuteWithFilters() {
	set := NewSet("brands", MustNewLocalFileSystemLoader(""))
	if err := set.RegisterFilter("money", func(in, param *Value) (*Value, error) {
		return AsValue("DEFAULT " + in.String()), nil
	}); err != nil {
		panic(err)
	}

	// Compiled once (FromCache would hand back this same instance) and reused
	// for every brand request.
	page := Must(set.FromString("{{ amount|money }}"))

	// The EUR implementation rewrites the caller-owned mapping before it
	// returns. The render already holds its own snapshot and is unaffected.
	overrides := map[string]FilterFunction{}
	overrides["money"] = func(in, param *Value) (*Value, error) {
		overrides["money"] = func(in, param *Value) (*Value, error) {
			return AsValue("JPY " + in.String()), nil
		}
		return AsValue("EUR " + in.String()), nil
	}

	first, err := page.ExecuteWithFilters(Context{"amount": 1000}, overrides)
	if err != nil {
		panic(err)
	}
	fmt.Println(first)

	// Another request passes its own implementation; nothing from the previous
	// request leaks into it.
	usd := map[string]FilterFunction{
		"money": func(in, param *Value) (*Value, error) {
			return AsValue("USD " + in.String()), nil
		},
	}
	second, err := page.ExecuteWithFilters(Context{"amount": 1000}, usd)
	if err != nil {
		panic(err)
	}
	fmt.Println(second)

	// Requests using the regular Execute entry point keep the binding that was
	// registered on the TemplateSet, so the next request inherits nothing.
	plain, err := page.Execute(Context{"amount": 1000})
	if err != nil {
		panic(err)
	}
	fmt.Println(plain)

	// Output:
	// EUR 1000
	// USD 1000
	// DEFAULT 1000
}

// ExampleTemplate_ExecuteWithFilters_rejected shows invalid override mappings
// being refused before rendering starts: built-in filter names (and likewise
// unregistered names or nil functions) cannot be replaced per render.
func ExampleTemplate_ExecuteWithFilters_rejected() {
	set := NewSet("brands", MustNewLocalFileSystemLoader(""))
	if err := set.RegisterFilter("money", func(in, param *Value) (*Value, error) {
		return AsValue("$" + in.String()), nil
	}); err != nil {
		panic(err)
	}
	page := Must(set.FromString("{{ amount|money }}"))

	_, err := page.ExecuteWithFilters(
		Context{"amount": 1},
		map[string]FilterFunction{
			"upper": func(in, param *Value) (*Value, error) { return in, nil },
		},
	)
	fmt.Println(err != nil)

	// Output:
	// true
}
