/**
 * Membership example: move a node and a subcluster without opening anything.
 *
 * Run with `node examples/membership.cjs`. Prints the node paths and the
 * display edges before and after a move, then opens every cluster and writes
 * out/membership.json with the restored counts.
 */
const fs = require("node:fs");
const path = require("node:path");

const { fixture } = require("../support/graph.cjs");

function pathOf(clustering, nodeId) {
  return clustering.findNode(nodeId);
}

function describeDisplayEdges(graph) {
  return graph.visibleEdges().map((edge) => ({
    from: edge.fromId,
    to: edge.toId,
    baseEdges: graph.clustering.getBaseEdges(edge.id),
  }));
}

function printState(label, graph) {
  const { clustering } = graph;
  console.log(`${label}:`);
  for (const id of ["a", "b", "c", "d", "keepA", "keepB", "outside"]) {
    console.log(`  path(${id}) = ${JSON.stringify(pathOf(clustering, id))}`);
  }
  console.log(`  direct members of A = ${JSON.stringify(clustering.getNodesInCluster("A").slice().sort())}`);
  console.log(`  direct members of B = ${JSON.stringify(clustering.getNodesInCluster("B").slice().sort())}`);
  console.log(`  direct members of Outer = ${JSON.stringify(clustering.getNodesInCluster("Outer").slice().sort())}`);
  console.log(`  display edges = ${JSON.stringify(describeDisplayEdges(graph), null, 0)}`);
}

function buildNested() {
  const graph = fixture();
  graph.cluster("A", ["a", "b", "keepA"]);
  graph.cluster("B", ["c", "d", "keepB"]);
  graph.cluster("Outer", ["A", "B"]);
  return graph;
}

function main() {
  const graph = buildNested();
  printState("Before the move", graph);

  const beforeEdgeIdentity = new Map(
    Object.entries(graph.body.edges).map(([id, edge]) => [id, edge]),
  );

  // Move the original node a into B; Outer and the nested clusters stay closed.
  graph.clustering.moveToCluster("a", "B");
  const pathAfterMove = pathOf(graph.clustering, "a");
  console.log(`\nMoved a to B -> path(a) = ${JSON.stringify(pathAfterMove)}`);
  printState("After moving a into B", graph);

  // Move the whole subcluster A into B as well, then open A before its parent.
  graph.clustering.moveToCluster("A", "B");
  console.log(`\nMoved cluster A to B -> path(b) = ${JSON.stringify(pathOf(graph.clustering, "b"))}`);
  graph.clustering.openCluster("A");
  console.log(`Opened A -> path(b) = ${JSON.stringify(pathOf(graph.clustering, "b"))}`);

  // Fully expand everything and check the original graph is restored.
  graph.clustering.openCluster("Outer");
  graph.clustering.openCluster("B");

  const restoredNodes = Object.keys(graph.body.nodes).length;
  const restoredEdges = Object.keys(graph.body.edges).length;
  let identityPreserved = 0;
  for (const [id, edge] of beforeEdgeIdentity) {
    if (edge.clusteringEdgeReplacingIds !== undefined) continue;
    if (graph.body.edges[id] === edge) identityPreserved++;
  }
  console.log(`\nRestored: nodes=${restoredNodes} edges=${restoredEdges} preservedOriginalEdges=${identityPreserved}`);

  const evidence = {
    pathAfterMove,
    restoredNodes,
    restoredEdges,
    preservedOriginalEdges: identityPreserved,
    originalEdgeIds: [...beforeEdgeIdentity.keys()].filter(
      (id) => beforeEdgeIdentity.get(id).clusteringEdgeReplacingIds === undefined,
    ),
  };

  fs.mkdirSync(path.resolve(__dirname, "..", "out"), { recursive: true });
  fs.writeFileSync(
    path.resolve(__dirname, "..", "out", "membership.json"),
    JSON.stringify(evidence, null, 2) + "\n",
  );
  console.log("\nWrote out/membership.json");
}

main();
