# Functions

Expr comes with a set of [builtin](language-definition.md) functions, but you can also define your own functions.

The easiest way to define a custom function is to add it to the environment.

```go
env := map[string]any{
    "add": func(a, b int) int {
        return a + b
    },
}
```

Or you can use functions defined on a struct:

```go
type Env struct{}

func (Env) Add(a, b int) int {
    return a + b
}
```

:::info
If functions are marked with [`ConstExpr`](./configuration.md#constexpr) option, they will be evaluated at compile time.
:::

The best way to define a function from a performance perspective is to use a [`Function`](https://pkg.go.dev/github.com/expr-lang/expr#Function) option.

```go
atoi := expr.Function(
    "atoi",
    func(params ...any) (any, error) {
        return strconv.Atoi(params[0].(string))
    },
)

program, err := expr.Compile(`atoi("42")`, atoi)
```

Type checker sees the `atoi` function as a function with a variadic number of arguments of type `any`, and returns 
a value of type `any`. But, we can specify the types of arguments and the return value by adding the correct function 
signature or multiple signatures.

```go
atoi := expr.Function(
    "atoi",
    func(params ...any) (any, error) {
        return strconv.Atoi(params[0].(string))
    },
    // highlight-next-line
    new(func(string) int),
)
```

Or we can simply reuse the strconv.Atoi function as a type:

```go
atoi := expr.Function(
    "atoi",
    func(params ...any) (any, error) {
        return strconv.Atoi(params[0].(string))
    },
    // highlight-next-line
    strconv.Atoi,
)
```

It is possible to define multiple signatures for a function:

```go
toInt := expr.Function(
    "toInt",
    func(params ...any) (any, error) {
        switch params[0].(type) {
        case float64:
            return int(params[0].(float64)), nil
        case string:
            return strconv.Atoi(params[0].(string))
        }
        return nil, fmt.Errorf("invalid type")
    },
    // highlight-start
    new(func(float64) int),
    new(func(string) int),
    // highlight-end
)
```

## Suspendable functions

When a rule needs to hand a request to the application event loop and resume later without keeping a blocked goroutine or re-running the expression, register the host with [`expr.SuspendFunction`](./suspend.md) instead of `expr.Function`. A suspendable function may return a normal result directly or a `Suspend` marker carrying an application token; `expr.Start` returns a `Continuation` that exposes the token and is resolved with `Resume`.

```go
program, err := expr.Compile(
    `lookup(#)`,
    expr.SuspendFunction("lookup", lookupFn, new(func(int) int)),
)
value, err, cont := expr.Start(program, nil)
for cont != nil {
    answer := appEventLoop(cont.Token) // application-defined request data
    value, err, cont = cont.Resume(answer, nil)
}
```

Programs containing suspendable functions are rejected by the synchronous `expr.Run` with `expr.ErrSuspendUnsupported` before any host side effect; see the [Suspendable functions](./suspend.md) guide for the complete example, error identity, one-shot continuation and memory-budget semantics.
