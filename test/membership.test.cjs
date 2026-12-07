const test = require("node:test");
const assert = require("node:assert/strict");

const { fixture } = require("../support/graph.cjs");

/**
 * Assert referential identity without letting Node's assert serializer walk
 * the (heavily cyclic) production Node/Edge graphs on failure.
 */
function sameObject(actual, expected, message) {
  assert.ok(actual === expected, message);
}

/**
 * Build the seven node example graph and nest A, B and then Outer, using the
 * production ClusterEngine through the same calls the public API uses.
 */
function buildNested() {
  const graph = fixture();
  graph.cluster("A", ["a", "b", "keepA"]);
  graph.cluster("B", ["c", "d", "keepB"]);
  graph.cluster("Outer", ["A", "B"]);
  return graph;
}

function snapshot(graph) {
  return {
    nodes: { ...graph.body.nodes },
    edges: { ...graph.body.edges },
    clusteredNodes: { ...graph.clustering.clusteredNodes },
  };
}

function originalEdges(graph) {
  const edges = {};
  for (const [id, edge] of Object.entries(graph.body.edges)) {
    if (edge.clusteringEdgeReplacingIds === undefined) edges[id] = edge;
  }
  return edges;
}

function originalNodes(graph) {
  const nodes = {};
  for (const [id, node] of Object.entries(graph.body.nodes)) {
    if (node.isCluster !== true) nodes[id] = node;
  }
  return nodes;
}

function directMembers(graph, clusterId) {
  return graph.clustering.getNodesInCluster(clusterId).slice().sort();
}

/**
 * Every id reachable through either replacement direction has to exist:
 * getClusteredEdges (base -> display) and getBaseEdges (display -> base)
 * may never point at a display edge that has been removed.
 */
function assertChainsAreLive(graph) {
  const { body, clustering } = graph;
  for (const edgeId of Object.keys(body.edges)) {
    const edge = body.edges[edgeId];
    for (const id of clustering.getClusteredEdges(edgeId)) {
      assert.ok(body.edges[id] !== undefined, `stale clustered id ${id} from ${edgeId}`);
    }
    if (edge.clusteringEdgeReplacingIds !== undefined) {
      for (const id of clustering.getBaseEdges(edgeId)) {
        assert.ok(body.edges[id] !== undefined, `stale base id ${id} from ${edgeId}`);
      }
    }
  }
}

function assertFullyRestored(graph, original) {
  const { body, clusters } = original;
  assert.deepEqual(
    Object.keys(body.nodes).slice().sort(),
    ["a", "b", "c", "d", "keepA", "keepB", "outside"].sort(),
  );
  assert.deepEqual(
    Object.keys(originalEdges(graph)).slice().sort(),
    ["ab", "ac", "ao", "bc", "cd", "loop"].sort(),
  );
  for (const [id, node] of Object.entries(original.nodes)) {
    sameObject(body.nodes[id], node, `original node ${id} preserved`);
  }
  for (const [id, edge] of Object.entries(original.edges)) {
    sameObject(body.edges[id], edge, `original edge ${id} preserved`);
    assert.equal(body.edges[id].fromId, original.edges[id].fromId, `from of ${id} preserved`);
    assert.equal(body.edges[id].toId, original.edges[id].toId, `to of ${id} preserved`);
  }
  assert.equal(body.edges.ac.options.physics, false);
  assert.equal(body.edges.loop.options.physics, false);
  assert.equal(body.edges.ab.options.physics, true);
  for (const [id, cluster] of Object.entries(original.clusters)) {
    assert.equal(body.nodes[id], undefined, `cluster ${id} was opened`);
  }
}

function captureOriginals(graph) {
  const clusters = { A: graph.body.nodes.A, B: graph.body.nodes.B, Outer: graph.body.nodes.Outer };
  return {
    body: graph.body,
    clusters,
    nodes: originalNodes(graph),
    edges: originalEdges(graph),
  };
}

test("moveToCluster moves an original node between nested clusters once", () => {
  const graph = buildNested();
  const { clustering, body } = graph;
  const originals = captureOriginals(graph);

  assert.deepEqual(clustering.findNode("a"), ["Outer", "A", "a"]);

  const positionsBefore = {};
  for (const [id, node] of Object.entries(body.nodes)) {
    positionsBefore[id] = { x: node.x, y: node.y };
  }

  const notifications = [];
  const observer = () => {
    const chain = clustering.getClusteredEdges("ao");
    notifications.push({
      path: clustering.findNode("a"),
      directA: directMembers(graph, "A"),
      directB: directMembers(graph, "B"),
      aoChainLive: chain.every((id) => body.edges[id] !== undefined),
      aoChainLength: chain.length,
    });
  };
  body.emitter.on("_dataChanged", observer);

  clustering.moveToCluster("a", "B");
  body.emitter.removeListener("_dataChanged", observer);

  assert.equal(notifications.length, 1, "exactly one data change notification");
  assert.deepEqual(notifications[0].path, ["Outer", "B", "a"]);
  assert.deepEqual(notifications[0].directA, ["b", "keepA"]);
  assert.deepEqual(notifications[0].directB, ["a", "c", "d", "keepB"]);
  assert.equal(notifications[0].aoChainLive, true, "observer sees the new live chain");
  assert.equal(notifications[0].aoChainLength, 2, "observer sees the new display edge");

  // The move itself never touches the x/y of any node or cluster.
  for (const [id, node] of Object.entries(body.nodes)) {
    assert.equal(node.x, positionsBefore[id].x, `x of ${id} unchanged`);
    assert.equal(node.y, positionsBefore[id].y, `y of ${id} unchanged`);
  }

  // Direct membership and the visible path agree with each other.
  assert.deepEqual(clustering.findNode("a"), ["Outer", "B", "a"]);
  assert.deepEqual(clustering.findNode("b"), ["Outer", "A", "b"]);
  assert.deepEqual(directMembers(graph, "A"), ["b", "keepA"]);
  assert.deepEqual(directMembers(graph, "B"), ["a", "c", "d", "keepB"]);
  assert.deepEqual(directMembers(graph, "Outer"), ["A", "B"]);

  // Original nodes, original edges and clusters keep their identity.
  for (const [id, node] of Object.entries(originals.nodes)) {
    sameObject(body.nodes[id], node, `node ${id} preserved`);
  }
  for (const [id, edge] of Object.entries(originals.edges)) {
    sameObject(body.edges[id], edge, `edge ${id} preserved`);
  }
  for (const [id, cluster] of Object.entries(originals.clusters)) {
    sameObject(body.nodes[id], cluster, `cluster ${id} preserved`);
  }
  // a->c is internal to B; a->b, b->c cross A/B; a->outside leaves B, but
  // everything still lives in Outer, so only the outer edge is displayed.
  assert.equal(clustering._isClusteredEdge("ac"), true, "ac is internal to B");
  const display = graph.visibleEdges();
  assert.equal(display.length, 1);
  assert.equal(display[0].fromId, "Outer");
  assert.equal(display[0].toId, "outside");
  assert.deepEqual(clustering.getBaseEdges(display[0].id), ["ao"]);
  assertChainsAreLive(graph);
});

test("expands outer first and inner last after a move", () => {
  const graph = buildNested();
  const originals = captureOriginals(graph);
  graph.clustering.moveToCluster("a", "B");

  graph.clustering.openCluster("Outer");
  assert.deepEqual(graph.clustering.findNode("a"), ["B", "a"]);
  assert.deepEqual(graph.clustering.findNode("b"), ["A", "b"]);
  assertChainsAreLive(graph);

  // One display edge for the A/B bundle (ab + bc) and one for a->outside.
  const visible = graph.visibleEdges();
  const visibleBases = visible.map((edge) => graph.clustering.getBaseEdges(edge.id).slice().sort());
  assert.deepEqual(visibleBases.sort(), [["ab", "bc"], ["ao"]].sort());
  for (const edge of visible) {
    for (const baseId of graph.clustering.getBaseEdges(edge.id)) {
      const base = originals.edges[baseId];
      const fromRoot = graph.clustering.findNode(base.fromId)[0];
      const toRoot = graph.clustering.findNode(base.toId)[0];
      assert.notEqual(fromRoot, toRoot, `cross-cluster base ${baseId}`);
      assert.deepEqual([edge.fromId, edge.toId].sort(), [fromRoot, toRoot].sort());
    }
  }

  graph.clustering.openCluster("A");
  graph.clustering.openCluster("B");
  assertFullyRestored(graph, originals);
});

test("expands inner first and outer last after a move", () => {
  const graph = buildNested();
  const originals = captureOriginals(graph);
  graph.clustering.moveToCluster("a", "B");

  // B is nested in Outer: opening it promotes a, c, d and keepB to Outer.
  graph.clustering.openCluster("B");
  assert.deepEqual(graph.clustering.findNode("a"), ["Outer", "a"]);
  assert.deepEqual(graph.clustering.findNode("c"), ["Outer", "c"]);
  assert.deepEqual(directMembers(graph, "Outer"), ["A", "a", "c", "d", "keepB"]);
  for (const id of ["a", "c", "d", "keepB"]) {
    assert.ok(!graph.clustering.findNode(id).includes("B"), `no old B parent on ${id}`);
  }
  assertChainsAreLive(graph);

  graph.clustering.openCluster("Outer");
  graph.clustering.openCluster("A");
  assertFullyRestored(graph, originals);
});

test("moves a whole subcluster and can open it before its new parent", () => {
  const graph = buildNested();
  const originals = captureOriginals(graph);
  const clusterA = graph.body.nodes.A;

  graph.clustering.moveToCluster("A", "B");
  assert.deepEqual(graph.clustering.findNode("b"), ["Outer", "B", "A", "b"]);
  assert.deepEqual(graph.clustering.findNode("keepA"), ["Outer", "B", "A", "keepA"]);
  sameObject(graph.body.nodes.A, clusterA, "A is the same cluster object");
  assert.deepEqual(directMembers(graph, "A"), ["a", "b", "keepA"], "A keeps its direct members");
  assert.deepEqual(directMembers(graph, "B"), ["A", "c", "d", "keepB"]);

  // Open the freshly moved subcluster first: its children join B.
  graph.clustering.openCluster("A");
  assert.deepEqual(graph.clustering.findNode("b"), ["Outer", "B", "b"]);
  assert.deepEqual(directMembers(graph, "B"), ["a", "b", "c", "d", "keepA", "keepB"]);
  assert.equal(graph.body.nodes.A, undefined, "A dissolved into B");

  graph.clustering.openCluster("Outer");
  graph.clustering.openCluster("B");
  assertFullyRestored(graph, originals);
});

test("promotes a node or a cluster to the outermost level with null", () => {
  const graph = buildNested();
  const originals = captureOriginals(graph);

  graph.clustering.moveToCluster("a", null);
  assert.deepEqual(graph.clustering.findNode("a"), ["a"]);
  assertChainsAreLive(graph);

  graph.clustering.moveToCluster("B", null);
  assert.deepEqual(graph.clustering.findNode("B"), ["B"]);
  assert.deepEqual(graph.clustering.findNode("c"), ["B", "c"]);
  assert.deepEqual(directMembers(graph, "Outer"), ["A"]);

  graph.clustering.openCluster("B");
  graph.clustering.openCluster("A");
  graph.clustering.openCluster("Outer");
  assertFullyRestored(graph, originals);
});

test("rejects unknown nodes, non clusters, self and cyclic targets without changes", () => {
  const graph = buildNested();
  const before = snapshot(graph);
  let notifications = 0;
  const observer = () => notifications++;
  graph.body.emitter.on("_dataChanged", observer);

  assert.throws(() => graph.clustering.moveToCluster("missing", "B"), /does not exist/);
  assert.throws(() => graph.clustering.moveToCluster("a", "missing"), /does not exist/);
  assert.throws(() => graph.clustering.moveToCluster("a", "outside"), /is not a cluster/);
  assert.throws(() => graph.clustering.moveToCluster("Outer", "Outer"), /own descendant/);
  assert.throws(() => graph.clustering.moveToCluster("Outer", "A"), /own descendant/);
  assert.throws(() => graph.clustering.moveToCluster("Outer", "B"), /own descendant/);

  graph.body.emitter.removeListener("_dataChanged", observer);
  assert.equal(notifications, 0, "rejections do not notify");

  // Every node, edge and membership entry was left exactly as it was.
  for (const [id, node] of Object.entries(before.nodes)) {
    sameObject(graph.body.nodes[id], node, `rejected move keeps node ${id}`);
  }
  for (const [id, edge] of Object.entries(before.edges)) {
    sameObject(graph.body.edges[id], edge, `rejected move keeps edge ${id}`);
  }
  for (const [id, entry] of Object.entries(before.clusteredNodes)) {
    assert.equal(graph.clustering.clusteredNodes[id].clusterId, entry.clusterId);
  }
});

test("moving to the same direct parent is a no-op", () => {
  const graph = buildNested();
  const before = snapshot(graph);
  let notifications = 0;
  graph.body.emitter.on("_dataChanged", () => notifications++);

  graph.clustering.moveToCluster("a", "B");
  assert.equal(notifications, 1, "the real move notifies once");
  const afterMove = snapshot(graph);

  graph.clustering.moveToCluster("a", "B");
  assert.equal(notifications, 1, "the no-op does not notify");

  for (const [id, node] of Object.entries(afterMove.nodes)) {
    sameObject(graph.body.nodes[id], node, `no-op keeps node ${id}`);
  }
  for (const [id, edge] of Object.entries(afterMove.edges)) {
    sameObject(graph.body.edges[id], edge, `no-op keeps edge ${id}`);
  }
  // A cluster that never moved is untouched as well.
  sameObject(graph.body.nodes.Outer, before.nodes.Outer, "Outer untouched");
});

test("auto opens the source cluster when it drops below its threshold", () => {
  const graph = fixture();
  graph.cluster("S", ["a", "b"]);
  graph.cluster("T", ["c", "d", "keepB"]);

  // allowSingleNodeCluster is on: one remaining member keeps S alive.
  graph.clustering.moveToCluster("a", "T");
  assert.deepEqual(graph.clustering.findNode("b"), ["S", "b"]);

  // Losing the last member auto opens S, following the existing rule.
  graph.clustering.moveToCluster("b", "T");
  assert.equal(graph.body.nodes.S, undefined, "empty source cluster opened");
  assert.deepEqual(graph.clustering.findNode("a"), ["T", "a"]);
  assert.deepEqual(graph.clustering.findNode("b"), ["T", "b"]);
  assert.deepEqual(directMembers(graph, "T"), ["a", "b", "c", "d", "keepB"]);
  assertChainsAreLive(graph);

  graph.clustering.openCluster("T");
  assert.equal(Object.keys(graph.body.nodes).length, 7);
  assert.equal(Object.keys(graph.body.edges).length, 6);
  assert.equal(graph.body.edges.loop.options.physics, false);
});

test("DataSet edge updates and removals refresh the current replacement chain", () => {
  const graph = buildNested();
  const originals = captureOriginals(graph);
  graph.clustering.moveToCluster("a", "B");

  // Update a style option on an original edge which is currently displayed.
  graph.body.data.edges.update({ id: "ao", color: { color: "red" } });
  assertChainsAreLive(graph);
  const chain = graph.clustering.getClusteredEdges("ao");
  const display = graph.body.edges[chain[chain.length - 1]];
  assert.ok(display !== undefined, "display edge found");
  assert.equal(display.options.color.color, "red", "update flows into the display edge");
  assert.deepEqual(graph.clustering.getBaseEdges(display.id).slice().sort(), ["ao"]);

  // Remove an original edge which is internal to B; its chain disappears.
  graph.body.data.edges.remove("ac");
  assertChainsAreLive(graph);
  assert.equal(graph.body.edges.ac, undefined, "removed original is gone");
  for (const edge of graph.visibleEdges()) {
    for (const id of graph.clustering.getBaseEdges(edge.id)) {
      assert.ok(originals.edges[id] !== undefined, `still original ${id}`);
    }
  }

  // Add a new cross cluster edge through the original DataSet.
  graph.body.data.edges.add({ id: "bd", from: "b", to: "d", physics: true, smooth: false });
  assertChainsAreLive(graph);
  const addedChain = graph.clustering.getClusteredEdges("bd");
  assert.equal(addedChain[addedChain.length - 1], "bd", "new edge is not yet represented at top");
  assert.equal(graph.clustering._isClusteredEdge("bd"), true, "b and d both live inside Outer");

  graph.clustering.openCluster("Outer");
  graph.clustering.openCluster("A");
  graph.clustering.openCluster("B");
  assert.equal(Object.keys(graph.body.edges).length, 6, "five originals plus one added");
  for (const [id, edge] of Object.entries(originals.edges)) {
    if (id === "ac") {
      assert.equal(graph.body.edges[id], undefined, "removed original stays removed");
    } else {
      sameObject(graph.body.edges[id], edge, `original edge ${id} survives`);
    }
  }
  assert.equal(graph.body.edges.loop.options.physics, false);
  assert.ok(graph.body.edges.bd !== undefined);
});

test("releaseFunction position policy still applies to a plain cluster", () => {
  const graph = fixture();
  graph.cluster("A", ["a", "b", "keepA"]);
  const clusterPosition = { x: graph.body.nodes.A.x, y: graph.body.nodes.A.y };
  let seen = 0;
  graph.clustering.openCluster("A", {
    releaseFunction(position, positions) {
      const result = {};
      for (const id of Object.keys(positions)) {
        seen++;
        result[id] = { x: position.x + 10, y: position.y - 10 };
      }
      return result;
    },
  });

  assert.equal(seen, 3, "releaseFunction saw every direct member");
  for (const id of ["a", "b", "keepA"]) {
    assert.equal(graph.body.nodes[id].x, clusterPosition.x + 10);
    assert.equal(graph.body.nodes[id].y, clusterPosition.y - 10);
  }
  assert.equal(Object.keys(graph.body.nodes).length, 7);
  assert.equal(Object.keys(graph.body.edges).length, 6);
});

test("moves nodes between three levels of nesting and restores each parent", () => {
  const graph = fixture();
  graph.cluster("Inner", ["a", "b"]);
  graph.cluster("Middle", ["Inner", "keepA"]);
  graph.cluster("Top", ["Middle", "c", "d", "keepB"]);
  assert.deepEqual(graph.clustering.findNode("a"), ["Top", "Middle", "Inner", "a"]);
  const originals = captureOriginals(graph);

  // Move the innermost cluster into Top: only its direct parent changes.
  const inner = graph.body.nodes.Inner;
  graph.clustering.moveToCluster("Inner", "Top");
  assert.deepEqual(graph.clustering.findNode("b"), ["Top", "Inner", "b"]);
  assert.deepEqual(directMembers(graph, "Middle"), ["keepA"]);
  assert.deepEqual(directMembers(graph, "Top"), ["Inner", "Middle", "c", "d", "keepB"]);
  sameObject(graph.body.nodes.Inner, inner, "Inner object preserved");
  assert.deepEqual(directMembers(graph, "Inner"), ["a", "b"], "Inner keeps its members");

  // Move a leaf node up two levels and into another cluster.
  graph.clustering.moveToCluster("a", "Top");
  assert.deepEqual(graph.clustering.findNode("a"), ["Top", "a"]);
  assert.deepEqual(directMembers(graph, "Inner"), ["b"]);
  assertChainsAreLive(graph);

  // Open Top first, then all the rest in any order.
  graph.clustering.openCluster("Top");
  graph.clustering.openCluster("Middle");
  graph.clustering.openCluster("Inner");
  assertFullyRestored(graph, originals);
});

