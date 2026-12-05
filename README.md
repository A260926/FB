
# do - Dependency Injection

[![tag](https://img.shields.io/github/tag/samber/do.svg)](https://github.com/samber/do/releases)
![Go Version](https://img.shields.io/badge/Go-%3E%3D%201.18-%23007d9c)
[![GoDoc](https://godoc.org/github.com/samber/do?status.svg)](https://pkg.go.dev/github.com/samber/do)
![Build Status](https://github.com/samber/do/actions/workflows/test.yml/badge.svg)
[![Go report](https://goreportcard.com/badge/github.com/samber/do)](https://goreportcard.com/report/github.com/samber/do)
[![Coverage](https://img.shields.io/codecov/c/github/samber/do)](https://codecov.io/gh/samber/do)
[![License](https://img.shields.io/github/license/samber/do)](./LICENSE)

**⚙️ A dependency injection toolkit based on Go 1.18+ Generics.**

This library implements the Dependency Injection design pattern. It may replace the fantastic `uber/dig` package. `samber/do` uses Go 1.18+ generics and therefore offers a type‑safe API.

![image](https://github.com/user-attachments/assets/81b91fa7-cdb4-4094-94ba-a0179abc6bf7)

**See also:**

- [samber/ro](https://github.com/samber/ro): Reactive Programming for Go: declarative and composable API for event-driven applications
- [samber/lo](https://github.com/samber/lo): A Lodash-style Go library based on Go 1.18+ Generics
- [samber/mo](https://github.com/samber/mo): Monads based on Go 1.18+ Generics (Option, Result, Either...)
- [samber/cc-skills-golang](https://github.com/samber/cc-skills-golang): AI Agent Skills for Golang

----

<div align="center">
  <sup><b>💖 Sponsored by:</b></sup>
  <br>
  <a href="https://www.dbos.dev/?utm_campaign=gh-smbr">
    <div>
	  <img width="200" alt="dbos" src="https://github.com/user-attachments/assets/d583cb62-7735-4d3c-beb7-e6ef1a5faf49" />
    </div>
    <div>
      DBOS - Durable workflow orchestration library for Go
    </div>
  </a>
</div>

----

**Why this name?**

I love the **short name** for such a utility library. This name is the sum of `DI` and `Go` and no Go package uses this name.

## 💡 Features

- **📒 Service registration**
  - Register by type
  - Register by name
  - Register multiple services from a package at once
- **🪃 Service invocation**
  - Eager loading
  - Lazy loading
  - Transient loading
  - Request-scoped loading (`ProvideScoped` / `ProvideNamedScoped`: one shared
    declaration at the root, one isolated instance per request scope)
  - Tag-based invocation
  - Circular dependency detection
- **🧙‍♂️ Service aliasing**
  - Implicit (provide struct, invoke interface)
  - Explicit (provide struct, bind interface, invoke interface)
- **🔁 Service lifecycle**
  - Health check
  - Graceful unload (shutdown)
  - Dependency-aware parallel shutdown
  - Lifecycle hooks
- **📦 Scope (a.k.a module) tree**
  - Visibility control
  - Dependency grouping
- **📤 Container**
  - Dependency graph resolution and visualization
  - Default container
  - Container cloning
  - Service override
- **🧪 Debugging & introspection**
  - Explain APIs: scope tree and service dependencies
  - Web UI & HTTP middleware (std, Gin, Fiber, Echo, Chi)
- **🌈 Lightweight, no dependencies**
- **🔅 No code generation**
- **😷 Type‑safe API**

## 🚀 Install

```sh
# v2 (latest)
go get github.com/samber/do/v2@latest

# v1
go get github.com/samber/do@v1.6.0

# AI Agent Skill
npx skills add https://github.com/samber/cc-skills-golang --skill golang-samber-do
```

This library is v2 and follows SemVer strictly.

No breaking changes will be made to exported APIs before v3.0.0.

This library has no dependencies except the Go std lib.

### 🔥 Migration from v1 to v2

[Documentation here](https://do.samber.dev/docs/upgrading/from-v1-x-to-v2)

## 🎒 Request-scoped services (`ProvideScoped`)

In a web service, infrastructure services (database pools, HTTP clients, …) are
usually **root singletons**, while units of work, request handlers and request
configurations must live for exactly one request. Instead of copying a
registration function into every request scope, declare the short-lived services
**once on the root container** with `ProvideScoped` / `ProvideNamedScoped` and
let each request child scope own its instances:

```go
root := do.New()

// Shared, root-owned configuration default (a plain value is visible to every
// scope unless the scope overrides it).
do.ProvideValue(root, RequestConfig{Tenant: "default"})

// A long-lived root singleton: a real connection pool.
do.Provide(root, func(i do.Injector) (*ConnectionPool, error) {
    return openPool()
})

// Request-scoped declarations live on the root, but their instances belong to
// the concrete scope from which they are resolved.
do.ProvideScoped(root, func(i do.Injector) (*UnitOfWork, error) {
    cfg := do.MustInvoke[RequestConfig](i)    // reads the REQUEST scope override
    pool := do.MustInvoke[*ConnectionPool](i) // still resolves the root singleton
    return newUnitOfWork(cfg, pool), nil
})
do.ProvideScoped(root, func(i do.Injector) (*RequestHandler, error) {
    uow := do.MustInvoke[*UnitOfWork](i) // same request-owned UnitOfWork
    return &RequestHandler{UoW: uow}, nil
})

// Explicit interface aliases are entries to the same scoped instance.
do.MustAs[*UnitOfWork, UnitOfWorkInterface](root)
do.MustAs[*RequestHandler, HandlerInterface](root)

func handleRequest(w http.ResponseWriter, r *http.Request, root *do.RootScope) {
    // One child scope per request.
    reqScope := root.Scope("request-" + requestID(r))

    // Per-request configuration override, visible to the scoped providers.
    do.ProvideValue(reqScope, RequestConfig{Tenant: tenantFrom(r)})

    handler := do.MustInvoke[*RequestHandler](reqScope)
    _ = handler.ServeHTTP(w, r)

    // Releases the request-owned Handler and UnitOfWork in dependency reverse
    // order, each actual instance exactly once. The root pool is untouched.
    defer reqScope.Shutdown()
}
```

Contract of scoped services:

- **Declaration at root, instance at scope.** `ProvideScoped` registers the
  provider in the injector you pass (typically the root); the successfully built
  instance is cached per concrete resolving scope. Type invocation, named
  invocation (`ProvideNamedScoped`), explicit aliases (`As` / `AsNamed`) and
  struct-tag injection all resolve to the same instance inside one scope.
- **Isolation.** Sibling scopes and parent/child scopes never share a scoped
  instance. Resolving a scoped service directly from the root makes the root the
  owner of that instance.
- **Scope-local configuration.** The provider receives an injector rooted at the
  resolving scope, so `ProvideValue(reqScope, ...)` overrides are read instead of
  always falling back to the declaration scope.
- **Lifecycle follows resolution.** Shutting down a scope closes its built
  scoped instances in dependency reverse order; aliases only forward to the same
  instance and never close it twice. Scoped declarations that were never
  resolved are not constructed by health checks, listing or shutdown. Health
  checks on a scope only observe that scope's built instances, and
  `ListInvokedServices` / the dependency graph report the owning scope's ID.
- **Concurrency and retries.** The first concurrent resolution of a scoped
  service in one scope runs the provider once; other callers share the result.
  Construction is locked per scope, so a slow request never blocks another
  request's same-named service. Provider errors and panics are not cached: the
  next resolution retries. Circular dependencies still fail with
  `ErrCircularDependency` without re-entering the construction lock.
- **No capture by long-lived singletons.** An ordinary root singleton must not
  store a request-scoped instance while it is being constructed — even if the
  singleton was first triggered by a request. Such a resolution fails before
  the scoped provider runs with an error wrapping
  `do.ErrScopedDependency` (use `errors.Is`), including the dependency chain.
  Register the singleton as request-scoped too, or pass the scoped dependency
  explicitly per request.
- **Clones.** `root.Clone()` inherits the scoped declarations; cloned scopes
  rebuild scoped instances lazily and never share them with the original tree,
  and the two trees can be shut down independently.
- Ordinary `Provide` (lazy singleton), `ProvideValue` and `ProvideTransient`
  keep their existing semantics unchanged.

The executable contract lives in `integration/scoped_contract_test.go`
(`TestScopedContract`); it covers the HTTP two-request path, channel-controlled
concurrent construction, tenant overrides, alias/struct identity, graph
attribution, health checks, reverse-order once-only shutdown, failure retry,
the singleton-capture rejection, circular dependencies and cloning.

## 🤠 Documentation

- [GoDoc: https://godoc.org/github.com/samber/do/v2](https://godoc.org/github.com/samber/do/v2)
- [Documentation](https://do.samber.dev/docs/getting-started)
- [Examples](https://github.com/samber/do/tree/master/examples)
- [Project templates](https://do.samber.dev/examples)

## 🎬 Project boilerplate

- [do-template-api](https://github.com/samber/do-template-api)
- [do-template-worker](https://github.com/samber/do-template-worker)
- [do-template-cli](https://github.com/samber/do-template-cli)

## 🤝 Contributing

- Ping me on Twitter [@samuelberthe](https://twitter.com/samuelberthe) (DMs, mentions, whatever :))
- Fork the [project](https://github.com/samber/do)
- Fix [open issues](https://github.com/samber/do/issues) or request new features

Don't hesitate ;)

```bash
# Install some dev dependencies
make tools

# Run tests
make test
# or
make watch-test
```

## 👤 Contributors

![Contributors](https://contrib.rocks/image?repo=samber/do)

## 💫 Show your support

Give a ⭐️ if this project helped you!

[![GitHub Sponsors](https://img.shields.io/github/sponsors/samber?style=for-the-badge)](https://github.com/sponsors/samber)

## 📝 License

Copyright © 2022 [Samuel Berthe](https://github.com/samber).

This project is [MIT](./LICENSE) licensed.
