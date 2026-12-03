gofuzz
======

gofuzz is a library for populating go objects with random values.

[![GoDoc](https://godoc.org/github.com/google/gofuzz?status.svg)](https://godoc.org/github.com/google/gofuzz)

This is useful for testing:

* Do your project's objects really serialize/unserialize correctly in all cases?
* Is there an incorrectly formatted object that will cause your project to panic?

Import with ```import "github.com/google/gofuzz"```

You can use it on single variables:
```go
f := fuzz.New()
var myInt int
f.Fuzz(&myInt) // myInt gets a random value.
```

You can use it on maps:
```go
f := fuzz.New().NilChance(0).NumElements(1, 1)
var myMap map[ComplexKeyType]string
f.Fuzz(&myMap) // myMap will have exactly one element.
```

Customize the chance of getting a nil pointer:
```go
f := fuzz.New().NilChance(.5)
var fancyStruct struct {
  A, B, C, D *string
}
f.Fuzz(&fancyStruct) // About half the pointers should be set.
```

You can even customize the randomization completely if needed:
```go
type MyEnum string
const (
        A MyEnum = "A"
        B MyEnum = "B"
)
type MyInfo struct {
        Type MyEnum
        AInfo *string
        BInfo *string
}

f := fuzz.New().NilChance(0).Funcs(
        func(e *MyInfo, c fuzz.Continue) {
                switch c.Intn(2) {
                case 0:
                        e.Type = A
                        c.Fuzz(&e.AInfo)
                case 1:
                        e.Type = B
                        c.Fuzz(&e.BInfo)
                }
        },
)

var myObject MyInfo
f.Fuzz(&myObject) // Type will correspond to whether A or B info is set.
```

## Checking generator field permissions

`FuzzWithPermissions` is an opt-in variant of `Fuzz` for local toy
configuration structs (exported scalar, array and struct fields only). It runs
on a private copy and only replaces your object if every custom fuzz function
stays within the field paths it is declared responsible for; otherwise the
object is left untouched and a `*PermissionError` names the offending field and
the generator type, without including field values. Paths are relative to each
registered generator type and use Go field names:

```go
type DisplaySettings struct {
	Font   string
	Layout int
}
type Config struct {
	Display DisplaySettings
	Audit   struct{ Enabled bool }
}

f := fuzz.NewWithSeed(41).NilChance(0).Funcs(
	func(c *Config, c2 fuzz.Continue) { c2.Fuzz(&c.Display) },
	func(d *DisplaySettings, _ fuzz.Continue) { d.Font = "fixed" },
)

var cfg Config
err := f.FuzzWithPermissions(&cfg, fuzz.FieldPermission{
	reflect.TypeOf(&Config{}):          {"Display"},
	reflect.TypeOf(&DisplaySettings{}): {"Font"},
})
```

When a callback hands a sub-struct to another generator via
`Continue.Fuzz`, only that sub-struct is covered by the receiving generator's
permissions; `Continue.FuzzNoCustom` covers default generation of just the
passed sub-struct. A field written back to its original value counts as
unchanged. Default generation and `SkipFieldsWithPattern` keep their existing
rules; only custom callbacks are checked.

See more examples in ```example_test.go```.

## dvyukov/go-fuzz integration

You can use this library for easier [go-fuzz](https://github.com/dvyukov/go-fuzz)ing.
go-fuzz provides the user a byte-slice, which should be converted to different inputs
for the tested function. This library can help convert the byte slice. Consider for
example a fuzz test for a the function `mypackage.MyFunc` that takes an int arguments:
```go
// +build gofuzz
package mypackage

import fuzz "github.com/google/gofuzz"

func Fuzz(data []byte) int {
        var i int
        fuzz.NewFromGoFuzz(data).Fuzz(&i)
        MyFunc(i)
        return 0
}
```

Happy testing!
