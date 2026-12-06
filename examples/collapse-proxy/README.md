# Collapse proxy example

An operable nested-grouping example for the `collapse-proxy` feature.

It builds two nested collapsible groups (`outer` contains `inner`, which
contains nodes `a` and `a2`), a second group `g2` with node `c`, and three
kinds of connections:

- `external`: a real `a -> b` edge crossing the `outer` group boundary;
- `internal`: an `a -> a2` edge fully contained in a group;
- `between`: an `a -> c` edge connecting the two groups.

## What it demonstrates

- The model always keeps the real source, target and waypoints. While a group
  is collapsed, external edges are visually projected onto the boundary of
  the outermost visible collapsed group; the canonical connection is never
  rewritten to point at the group.
- Edges whose two ends are hidden by the same collapsed group are not drawn,
  and their external labels are hidden with them.
- Nested collapse lands the proxy on the outermost visible collapsed
  ancestor.
- Moving a collapsed group moves its children and keeps the proxy attached.
- Reconnecting requires choosing a concrete node; reconnecting onto the
  collapsed group itself is rejected by a rule.
- Undo / redo restores collapse state, the real connections and the display
  geometry together.
- Selection, hover and the connection hit area follow the visible proxy.

## Run it

Build the bundle (a browser is required to open the page; the build itself
runs without a server):

```sh
node examples/collapse-proxy/build.cjs
```

Then open `index.html`, for example with any static file server, and use the
toolbar to toggle, move, reconnect, delete and undo / redo. The right-hand
panel prints the model endpoints next to the derived display proxies.
