Run `node support/baseline.cjs` for the existing nested clustering path. Run `node support/target.cjs` after adding `test/membership.test.cjs` and `examples/membership.cjs`.

`graph.cjs` assembles the production NodesHandler, EdgesHandler, ClusterEngine, Node, Edge and DataSet. The `_dataChanged` listener calls the same production refresh methods used by Network. Rendering, canvas measurement and physics simulation are not started; fixture coordinates are explicit. The only browser placeholder is the empty Element class used by a utility's `instanceof Element` guard. No graph operations are replaced by mocks.

`load.cjs` transpiles the current `lib/` JavaScript/TypeScript directly on every process run. TypeScript 5.9.3, vis-util 6.0.3, vis-data 8.0.6 and uuid 14.0.3 are pinned and included. The vis-util standalone distribution bundles its upstream helpers; their licenses are in `vendor/bundled-licenses`. No install or network request is needed.
