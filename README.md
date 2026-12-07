# pgweb

Simple web-based and cross platform PostgreSQL database explorer.

[![Release](https://img.shields.io/github/release/sosedoff/pgweb.svg?label=Release)](https://github.com/sosedoff/pgweb/releases)
[![Linux Build](https://github.com/sosedoff/pgweb/actions/workflows/checks.yml/badge.svg)](https://github.com/sosedoff/pgweb/actions?query=branch%3Amain)
[![Go Report Card](https://goreportcard.com/badge/github.com/sosedoff/pgweb)](https://goreportcard.com/report/github.com/sosedoff/pgweb)
[![GoDoc](https://pkg.go.dev/badge/github.com/sosedoff/pgweb)](https://pkg.go.dev/github.com/sosedoff/pgweb)
[![Docker Pulls](https://img.shields.io/docker/pulls/sosedoff/pgweb.svg)](https://hub.docker.com/r/sosedoff/pgweb/)

## Overview

Pgweb is a web-based database explorer for PostgreSQL, written in Go, and works
on Mac, Linux and Windows machines. Distributed as a simple binary with zero dependencies.
Very easy to use and packs just the right amount of features.

[See application screenshots](SCREENS.md)

## Features

- Cross-platform: Mac/Linux/Windows (64bit).
- Simple installation (distributed as a single binary).
- Zero dependencies.
- Works with PostgreSQL 9.6+.
- Supports native SSH tunnels.
- Multiple database sessions.
- Execute and analyze custom SQL queries.
- Transaction timelines: try SQL steps in one transaction with savepoint rollback, stop, and commit.
- Table and query data export to CSV/JSON/XML.
- Query history.
- Server bookmarks.

Visit [WIKI](https://github.com/sosedoff/pgweb/wiki) for more details.

## Demo

Visit https://pgweb-demo.fly.dev/ to see Pgweb in action.

## Installation

- [Precompiled binaries](https://github.com/sosedoff/pgweb/releases) for supported operating systems are available.
- [More installation options](https://github.com/sosedoff/pgweb/wiki/Installation)

## Usage

Start server:

```
pgweb
```

You can also provide connection flags:

```
pgweb --host localhost --user myuser --db mydb
```

Connection URL scheme is also supported:

```
pgweb --url postgres://user:password@host:port/database?sslmode=[mode]
pgweb --url "postgres:///database?host=/absolute/path/to/unix/socket/dir"
```

### Multiple database sessions

To enable multiple database sessions in pgweb, start the server with:

```
pgweb --sessions
```

Or set environment variable:

```
PGWEB_SESSIONS=1 pgweb
```

### Transaction timeline

The query page can run a sequence of SQL statements inside a single
transaction before deciding what to keep. Click **Begin Tx** in the query
editor actions: pgweb opens a transaction on a dedicated connection and
creates step 0. From then on, **Run Step** executes the editor query as the
next timeline step. Every successful statement becomes a node anchored with
a database savepoint, so you can see its result rows or affected row count
and later roll back to any kept node. The timeline bar under the editor
shows all nodes: kept nodes are green, failed or stopped nodes are red, and
nodes discarded by a rollback are shown struck-through.

Controls on the timeline bar:

- **Run Step** — execute the editor query as the next step.
- **Stop Step** — cancel the currently running step on the server and wait
  until the database confirms the step was undone; earlier steps are kept.
- Click the rollback icon on a kept node — roll the transaction back to that
  step. Later nodes are marked invalid and are never restored; the next
  executed step continues from the rollback point.
- **Commit** — commit all kept steps and close the timeline.
- **Rollback All** — roll the whole transaction back and close the timeline.

Notes and limits:

- Timeline steps run on one dedicated database connection for the whole
  transaction; regular (non-timeline) queries keep using the connection
  pool as before, with the same result formats and read-only restrictions.
- Manual transaction or savepoint statements (`BEGIN`, `COMMIT`, `ROLLBACK`,
  `SAVEPOINT`, ...) are rejected as timeline steps; use the timeline
  controls instead.
- A failed step only undoes itself: the transaction is rolled back to the
  last kept node, so earlier steps stay queryable and committable.
- While a step is running, other timeline operations report a busy
  conflict; stopping a step requires the identity of that exact execution,
  so a late stop request can never cancel a newer step.
- Disconnecting, switching databases, or session cleanup cancels any
  running step and rolls the uncommitted transaction back before the
  connection is released. If the connection is lost and the kept prefix can
  no longer be preserved, the timeline is marked terminated and can no
  longer be committed.

Example session — two good steps, a third one that fails (or is stopped),
a rollback, one more step, then commit:

1. Click **Begin Tx** — the timeline shows node `begin` (step 0).
2. Run `INSERT INTO items VALUES ('a')` with **Run Step** — node `#1` turns
   green; the result shows one row affected.
3. Run `INSERT INTO items VALUES ('b')` — node `#2` turns green.
4. Run `INSERT INTO items VALUES ('fail')` (or a slow query and press
   **Stop Step**) — node `#3` turns red with the database error (or the
   cancellation); only this step is undone, `#1` and `#2` are intact.
5. Run `SELECT * FROM items` — node `#4` shows rows `a` and `b`, proving
   the transaction recovered after the failed step.
6. Click the rollback icon on node `#1` — nodes `#2` and `#4` are now
   struck-through (invalid); the database keeps only step `#1`'s changes.
7. Run `INSERT INTO items VALUES ('c')` — a new node `#5` continues from
   the rollback point; the discarded nodes stay invalid.
8. Click **Commit** — the timeline closes as committed, and
   `SELECT * FROM items` through the regular **Run Query** button now
   returns `a` and `c`.

The same flow is available over HTTP: `POST /api/timeline/begin`,
`POST /api/timeline/exec`, `POST /api/timeline/rollback`,
`POST /api/timeline/commit`, `POST /api/timeline/abort`,
`POST /api/timeline/stop`, and `GET /api/timeline` for the current state.

## Testing

Before running tests, make sure you have PostgreSQL server running on `localhost:5432`
interface. Also, you must have `postgres` user that could create new databases
in your local environment. Pgweb server should not be running at the same time.

Execute test suite:

```
make test
```

If you're using Docker locally, you might also run pgweb test suite against
all supported PostgreSQL version with a single command:

```
make test-all
```

## Contribute

- Fork this repository
- Create a new feature branch for a new functionality or bugfix
- Commit your changes
- Execute test suite
- Push your code and open a new pull request
- Use [issues](https://github.com/sosedoff/pgweb/issues) for any questions
- Check [wiki](https://github.com/sosedoff/pgweb/wiki) for extra documentation

## License

The MIT License (MIT). See [LICENSE](LICENSE) file for more details.
