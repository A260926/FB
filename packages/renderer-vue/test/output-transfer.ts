/**
 * Tests for Graph.transferOutputConnections and the shift+drag output-transfer interaction.
 * Loaded by task_support/run.cjs; do not import .vue files here (esbuild cannot parse them).
 */
import type { Connection, Graph, IConnection } from "@baklavajs/core";

import { provideTemporaryConnection } from "../src/editor/temporaryConnection";
import { providePlugin } from "../src/utility/useViewModel";
import { useCommandHandler } from "../src/commands";
import {
    useHistory,
    CLEAR_HISTORY_COMMAND,
    COMMIT_TRANSACTION_COMMAND,
    REDO_COMMAND,
    START_TRANSACTION_COMMAND,
    UNDO_COMMAND,
} from "../src/history";
import { TemporaryConnectionState } from "../src/connection/connection";

interface RunDeps {
    assert: any;
    core: any;
    vue: any;
    load: (relativePath: string) => any;
}

export async function run({ assert, core, vue, load }: RunDeps) {
    const TestNode = load("packages/core/test/TestNode.ts").default;
    const OutputNode = load("packages/core/test/OutputNode.ts").default;

    /** Creates an editor with two TestNodes (outputs.b) and three OutputNodes (inputs.input) */
    const setup = () => {
        const editor = new core.Editor();
        const graph: Graph = editor.graph;
        graph.panning = { x: 0, y: 0 };
        graph.scaling = 1;
        const src = graph.addNode(new TestNode())!;
        const dst = graph.addNode(new TestNode())!;
        const t1 = graph.addNode(new OutputNode())!;
        const t2 = graph.addNode(new OutputNode())!;
        const t3 = graph.addNode(new OutputNode())!;
        return { editor, graph, src, dst, t1, t2, t3 };
    };

    const fanout = (s: ReturnType<typeof setup>) => {
        const c1 = s.graph.addConnection(s.src.outputs.b, s.t1.inputs.input)!;
        const c2 = s.graph.addConnection(s.src.outputs.b, s.t2.inputs.input)!;
        return { c1, c2 };
    };

    const countEvents = (graph: Graph) => {
        const token = Symbol("countEvents");
        const counts = { add: 0, remove: 0, destruct: 0 };
        graph.events.addConnection.subscribe(token, () => counts.add++);
        graph.events.removeConnection.subscribe(token, () => counts.remove++);
        graph.connectionEvents.destruct.subscribe(token, () => counts.destruct++);
        return counts;
    };

    // ---------------------------------------------------------------------
    // 1. Normal two-branch migration keeps objects, ids, targets and counts
    // ---------------------------------------------------------------------
    {
        const s = setup();
        const { c1, c2 } = fanout(s);
        const keep = s.graph.addConnection(s.dst.outputs.b, s.t3.inputs.input)!;
        const counts = countEvents(s.graph);
        const idsBefore = s.graph.connections.map((c) => c.id);

        const r = s.graph.transferOutputConnections(s.src.outputs.b, s.dst.outputs.b);
        assert.equal(r.ok, true);
        assert.equal(r.reason, null);

        assert.equal(s.graph.connections.length, 3);
        assert.deepEqual(
            s.graph.connections.map((c) => c.id),
            idsBefore,
        );
        assert.ok(s.graph.connections[0] === c1 && s.graph.connections[1] === c2 && s.graph.connections[2] === keep);
        assert.equal(c1.from, s.dst.outputs.b);
        assert.equal(c2.from, s.dst.outputs.b);
        assert.equal(c1.to, s.t1.inputs.input);
        assert.equal(c2.to, s.t2.inputs.input);
        assert.equal(keep.from, s.dst.outputs.b);
        assert.equal(keep.to, s.t3.inputs.input);
        assert.equal(c1.destructed, false);
        assert.equal(c2.destructed, false);
        assert.equal(keep.destructed, false);
        assert.equal(s.src.outputs.b.connectionCount, 0);
        assert.equal(s.dst.outputs.b.connectionCount, 3);
        assert.equal(s.t1.inputs.input.connectionCount, 1);
        assert.equal(s.t2.inputs.input.connectionCount, 1);
        assert.equal(s.t3.inputs.input.connectionCount, 1);
        assert.equal(counts.add, 2);
        assert.equal(counts.remove, 2);
        assert.equal(counts.destruct, 0);
    }

    // ---------------------------------------------------------------------
    // 1b. No-op transfers: same interface, empty source
    // ---------------------------------------------------------------------
    {
        const s = setup();
        const { c1 } = fanout(s);
        const counts = countEvents(s.graph);

        const same = s.graph.transferOutputConnections(s.src.outputs.b, s.src.outputs.b);
        assert.equal(same.ok, true);
        assert.equal(same.reason, null);
        assert.equal(c1.from, s.src.outputs.b);
        assert.equal(s.src.outputs.b.connectionCount, 2);

        const empty = s.graph.transferOutputConnections(s.dst.outputs.b, s.src.outputs.b);
        assert.equal(empty.ok, true);
        assert.equal(empty.reason, null);
        assert.equal(s.dst.outputs.b.connectionCount, 0);
        assert.equal(s.src.outputs.b.connectionCount, 2);
        assert.equal(counts.add, 0);
        assert.equal(counts.remove, 0);
    }

    // ---------------------------------------------------------------------
    // 1c. Rejected operands: inputs, foreign graphs, removed interfaces
    // ---------------------------------------------------------------------
    {
        const s = setup();
        fanout(s);

        const fromInput = s.graph.transferOutputConnections(s.t1.inputs.input, s.dst.outputs.b);
        assert.equal(fromInput.ok, false);
        assert.equal(typeof fromInput.reason, "string");

        const toInput = s.graph.transferOutputConnections(s.src.outputs.b, s.t1.inputs.input);
        assert.equal(toInput.ok, false);
        assert.equal(typeof toInput.reason, "string");

        // interface of a different graph
        const otherGraph: Graph = new core.Graph(s.editor);
        const otherNode = otherGraph.addNode(new TestNode())!;
        const foreign = s.graph.transferOutputConnections(s.src.outputs.b, otherNode.outputs.b);
        assert.equal(foreign.ok, false);
        assert.equal(typeof foreign.reason, "string");
        const foreignSource = otherGraph.transferOutputConnections(s.src.outputs.b, otherNode.outputs.b);
        assert.equal(foreignSource.ok, false);

        // interface whose node was removed from the graph
        const removed = s.graph.addNode(new TestNode())!;
        s.graph.removeNode(removed);
        const dangling = s.graph.transferOutputConnections(s.src.outputs.b, removed.outputs.b);
        assert.equal(dangling.ok, false);
        assert.equal(typeof dangling.reason, "string");

        // interface of a node that was never placed
        const unplaced = new TestNode();
        const notPlaced = s.graph.transferOutputConnections(unplaced.outputs.b, s.dst.outputs.b);
        assert.equal(notPlaced.ok, false);

        // nothing changed by the rejected calls
        assert.equal(s.graph.connections.length, 2);
        assert.equal(s.src.outputs.b.connectionCount, 2);
        assert.equal(s.dst.outputs.b.connectionCount, 0);
    }

    // ---------------------------------------------------------------------
    // 1d. Self connections are rejected
    // ---------------------------------------------------------------------
    {
        const s = setup();
        const c1 = s.graph.addConnection(s.src.outputs.b, s.dst.inputs.a)!;
        const r = s.graph.transferOutputConnections(s.src.outputs.b, s.dst.outputs.b);
        assert.equal(r.ok, false);
        assert.equal(typeof r.reason, "string");
        assert.equal(c1.from, s.src.outputs.b);
        assert.equal(s.src.outputs.b.connectionCount, 1);
        assert.equal(s.dst.outputs.b.connectionCount, 0);
    }

    // ---------------------------------------------------------------------
    // 2. A veto on the second candidate leaves the first one untouched
    //    (checkConnection event, checkConnection hook, beforeAdd, beforeRemove)
    // ---------------------------------------------------------------------
    const expectRejectedBundle = (s: ReturnType<typeof setup>, c1: Connection, c2: Connection, counts: any, r: any) => {
        assert.equal(r.ok, false);
        assert.equal(typeof r.reason, "string");
        assert.equal(s.graph.connections.length, 2);
        assert.equal(c1.from, s.src.outputs.b);
        assert.equal(c2.from, s.src.outputs.b);
        assert.equal(s.src.outputs.b.connectionCount, 2);
        assert.equal(s.dst.outputs.b.connectionCount, 0);
        assert.equal(s.t1.inputs.input.connectionCount, 1);
        assert.equal(s.t2.inputs.input.connectionCount, 1);
        assert.equal(counts.add, 0);
        assert.equal(counts.remove, 0);
        assert.equal(counts.destruct, 0);
    };

    {
        // veto via checkConnection event on the second candidate only
        const s = setup();
        const { c1, c2 } = fanout(s);
        const counts = countEvents(s.graph);
        const token = Symbol("veto");
        s.graph.events.checkConnection.subscribe(token, (data: any, prevent: () => void) => {
            if (data.from === s.dst.outputs.b && data.to === s.t2.inputs.input) {
                prevent();
            }
        });
        const r = s.graph.transferOutputConnections(s.src.outputs.b, s.dst.outputs.b);
        expectRejectedBundle(s, c1, c2, counts, r);
        s.graph.events.checkConnection.unsubscribe(token);
        // without the veto the same transfer succeeds
        const r2 = s.graph.transferOutputConnections(s.src.outputs.b, s.dst.outputs.b);
        assert.equal(r2.ok, true);
        assert.equal(s.dst.outputs.b.connectionCount, 2);
    }

    {
        // veto via checkConnection hook on the second candidate only
        const s = setup();
        const { c1, c2 } = fanout(s);
        const counts = countEvents(s.graph);
        const token = Symbol("vetoHook");
        s.graph.hooks.checkConnection.subscribe(token, (data: any) => ({
            connectionAllowed: !(data.from === s.dst.outputs.b && data.to === s.t2.inputs.input),
            connectionsInDanger: [],
        }));
        const r = s.graph.transferOutputConnections(s.src.outputs.b, s.dst.outputs.b);
        expectRejectedBundle(s, c1, c2, counts, r);
        s.graph.hooks.checkConnection.unsubscribe(token);
    }

    {
        // veto via beforeAddConnection on the second candidate only
        const s = setup();
        const { c1, c2 } = fanout(s);
        const counts = countEvents(s.graph);
        const token = Symbol("vetoBeforeAdd");
        s.graph.events.beforeAddConnection.subscribe(token, (data: any, prevent: () => void) => {
            if (data.from === s.dst.outputs.b && data.to === s.t2.inputs.input) {
                prevent();
            }
        });
        const r = s.graph.transferOutputConnections(s.src.outputs.b, s.dst.outputs.b);
        expectRejectedBundle(s, c1, c2, counts, r);
        s.graph.events.beforeAddConnection.unsubscribe(token);
    }

    {
        // veto via beforeRemoveConnection on the second candidate only
        const s = setup();
        const { c1, c2 } = fanout(s);
        const counts = countEvents(s.graph);
        const token = Symbol("vetoBeforeRemove");
        s.graph.events.beforeRemoveConnection.subscribe(token, (conn: IConnection, prevent: () => void) => {
            if (conn === c2) {
                prevent();
            }
        });
        const r = s.graph.transferOutputConnections(s.src.outputs.b, s.dst.outputs.b);
        expectRejectedBundle(s, c1, c2, counts, r);
        s.graph.events.beforeRemoveConnection.unsubscribe(token);
    }

    // ---------------------------------------------------------------------
    // 2b. connectionsInDanger: foreign connections reject, own candidates are fine
    // ---------------------------------------------------------------------
    {
        const s = setup();
        const { c1, c2 } = fanout(s);
        const keep = s.graph.addConnection(s.dst.outputs.b, s.t3.inputs.input)!;
        const counts = countEvents(s.graph);
        const token = Symbol("foreignDanger");
        s.graph.hooks.checkConnection.subscribe(token, (data: any) => ({
            connectionAllowed: true,
            connectionsInDanger: data.from === s.dst.outputs.b ? [keep] : [],
        }));
        const r = s.graph.transferOutputConnections(s.src.outputs.b, s.dst.outputs.b);
        assert.equal(r.ok, false);
        assert.equal(typeof r.reason, "string");
        assert.equal(s.graph.connections.length, 3);
        assert.equal(c1.from, s.src.outputs.b);
        assert.equal(c2.from, s.src.outputs.b);
        assert.equal(keep.from, s.dst.outputs.b);
        assert.equal(s.dst.outputs.b.connectionCount, 1);
        assert.equal(counts.add, 0);
        assert.equal(counts.remove, 0);
        s.graph.hooks.checkConnection.unsubscribe(token);
    }

    {
        const s = setup();
        const { c1, c2 } = fanout(s);
        const token = Symbol("ownDanger");
        s.graph.hooks.checkConnection.subscribe(token, (data: any) => ({
            connectionAllowed: true,
            // the "endangered" connection is part of the transferred bundle itself
            connectionsInDanger: data.from === s.dst.outputs.b && data.to === s.t1.inputs.input ? [c1] : [],
        }));
        const r = s.graph.transferOutputConnections(s.src.outputs.b, s.dst.outputs.b);
        assert.equal(r.ok, true);
        assert.equal(r.reason, null);
        assert.equal(s.graph.connections.length, 2);
        assert.ok(s.graph.connections.includes(c1));
        assert.equal(c1.destructed, false);
        assert.equal(c1.from, s.dst.outputs.b);
        assert.equal(c2.from, s.dst.outputs.b);
        s.graph.hooks.checkConnection.unsubscribe(token);
    }

    // ---------------------------------------------------------------------
    // 3. Destination already has a duplicate connection to a target
    // ---------------------------------------------------------------------
    {
        const s = setup();
        const { c1, c2 } = fanout(s);
        const dup = s.graph.addConnection(s.dst.outputs.b, s.t1.inputs.input)!;
        const counts = countEvents(s.graph);
        const r = s.graph.transferOutputConnections(s.src.outputs.b, s.dst.outputs.b);
        assert.equal(r.ok, false);
        assert.equal(typeof r.reason, "string");
        assert.equal(s.graph.connections.length, 3);
        assert.equal(c1.from, s.src.outputs.b);
        assert.equal(c2.from, s.src.outputs.b);
        assert.equal(dup.from, s.dst.outputs.b);
        assert.equal(s.src.outputs.b.connectionCount, 2);
        assert.equal(s.dst.outputs.b.connectionCount, 1);
        assert.equal(counts.add, 0);
        assert.equal(counts.remove, 0);
    }

    // ---------------------------------------------------------------------
    // 4. Callbacks observe the original graph before the commit and the
    //    complete new graph in the add notifications afterwards
    // ---------------------------------------------------------------------
    {
        const s = setup();
        const { c1, c2 } = fanout(s);
        const keep = s.graph.addConnection(s.dst.outputs.b, s.t3.inputs.input)!;

        const phases: string[] = [];
        const assertOriginal = () => {
            assert.equal(s.graph.connections.length, 3);
            assert.equal(c1.from, s.src.outputs.b);
            assert.equal(c2.from, s.src.outputs.b);
            assert.equal(keep.from, s.dst.outputs.b);
            assert.equal(s.src.outputs.b.connectionCount, 2);
            assert.equal(s.dst.outputs.b.connectionCount, 1);
        };
        const assertFinal = () => {
            assert.equal(s.graph.connections.length, 3);
            assert.equal(c1.from, s.dst.outputs.b);
            assert.equal(c2.from, s.dst.outputs.b);
            assert.equal(keep.from, s.dst.outputs.b);
            assert.equal(s.src.outputs.b.connectionCount, 0);
            assert.equal(s.dst.outputs.b.connectionCount, 3);
        };

        const token = Symbol("phases");
        s.graph.events.checkConnection.subscribe(token, () => {
            phases.push("check");
            assertOriginal();
        });
        s.graph.hooks.checkConnection.subscribe(token, () => {
            phases.push("hook");
            assertOriginal();
            return { connectionAllowed: true, connectionsInDanger: [] };
        });
        s.graph.events.beforeAddConnection.subscribe(token, () => {
            phases.push("beforeAdd");
            assertOriginal();
        });
        s.graph.events.beforeRemoveConnection.subscribe(token, () => {
            phases.push("beforeRemove");
            assertOriginal();
        });
        s.graph.events.removeConnection.subscribe(token, () => {
            phases.push("remove");
            assertOriginal();
        });
        s.graph.events.addConnection.subscribe(token, () => {
            phases.push("add");
            assertFinal();
        });

        const r = s.graph.transferOutputConnections(s.src.outputs.b, s.dst.outputs.b);
        assert.equal(r.ok, true);

        // every migrated connection is notified exactly once per notification kind
        assert.equal(phases.filter((p) => p === "check").length, 2);
        assert.equal(phases.filter((p) => p === "hook").length, 2);
        assert.equal(phases.filter((p) => p === "beforeAdd").length, 2);
        assert.equal(phases.filter((p) => p === "beforeRemove").length, 2);
        assert.equal(phases.filter((p) => p === "remove").length, 2);
        assert.equal(phases.filter((p) => p === "add").length, 2);
        // all checks happen before any removal notification, all removals before any addition
        const firstRemove = phases.indexOf("remove");
        const firstAdd = phases.indexOf("add");
        assert.ok(phases.lastIndexOf("beforeRemove") < firstRemove);
        assert.ok(phases.lastIndexOf("remove") < firstAdd);
        assertFinal();
    }

    // ---------------------------------------------------------------------
    // 5. History: one undo restores the whole bundle, redo migrates again;
    //    rejected transfers do not occupy the history
    // ---------------------------------------------------------------------
    {
        const s = setup();
        const { c1, c2 } = fanout(s);
        const keep = s.graph.addConnection(s.dst.outputs.b, s.t3.inputs.input)!;

        const commands = useCommandHandler();
        const graphRef = vue.shallowRef(s.graph);
        const scope = vue.effectScope();
        scope.run(() => useHistory(graphRef, commands));

        // a rejected transfer inside a transaction leaves no history entry
        const vetoToken = Symbol("historyVeto");
        s.graph.events.checkConnection.subscribe(vetoToken, (data: any, prevent: () => void) => {
            if (data.from === s.dst.outputs.b) {
                prevent();
            }
        });
        commands.executeCommand(START_TRANSACTION_COMMAND);
        const rejected = s.graph.transferOutputConnections(s.src.outputs.b, s.dst.outputs.b);
        commands.executeCommand(COMMIT_TRANSACTION_COMMAND);
        assert.equal(rejected.ok, false);
        assert.equal(commands.canExecuteCommand(UNDO_COMMAND), false);
        s.graph.events.checkConnection.unsubscribe(vetoToken);

        // successful transfer becomes a single history entry
        commands.executeCommand(START_TRANSACTION_COMMAND);
        const r = s.graph.transferOutputConnections(s.src.outputs.b, s.dst.outputs.b);
        commands.executeCommand(COMMIT_TRANSACTION_COMMAND);
        assert.equal(r.ok, true);
        assert.equal(s.src.outputs.b.connectionCount, 0);
        assert.equal(s.dst.outputs.b.connectionCount, 3);
        assert.equal(commands.canExecuteCommand(UNDO_COMMAND), true);

        commands.executeCommand(UNDO_COMMAND);
        assert.equal(s.graph.connections.length, 3);
        assert.equal(s.src.outputs.b.connectionCount, 2);
        assert.equal(s.dst.outputs.b.connectionCount, 1);
        assert.deepEqual(
            s.graph.connections
                .filter((c: Connection) => c.from === s.src.outputs.b)
                .map((c: Connection) => c.id)
                .sort(),
            [c1.id, c2.id].sort(),
        );
        assert.equal(s.t1.inputs.input.connectionCount, 1);
        assert.equal(s.t2.inputs.input.connectionCount, 1);
        // the destination's own connection was never touched
        assert.ok(s.graph.connections.includes(keep));
        assert.equal(keep.from, s.dst.outputs.b);
        assert.equal(keep.destructed, false);
        assert.equal(s.t3.inputs.input.connectionCount, 1);

        commands.executeCommand(REDO_COMMAND);
        assert.equal(s.graph.connections.length, 3);
        assert.equal(s.src.outputs.b.connectionCount, 0);
        assert.equal(s.dst.outputs.b.connectionCount, 3);
        assert.deepEqual(
            s.graph.connections
                .filter((c: Connection) => c.from === s.dst.outputs.b && c !== keep)
                .map((c: Connection) => c.id)
                .sort(),
            [c1.id, c2.id].sort(),
        );
        assert.equal(keep.from, s.dst.outputs.b);
        assert.equal(keep.destructed, false);

        scope.stop();
    }

    // ---------------------------------------------------------------------
    // 6. Shift+drag interaction (Vue-mounted composable)
    // ---------------------------------------------------------------------
    {
        const commands = useCommandHandler();
        const graphRef = vue.shallowRef(null as Graph | null);
        const vm = {
            commandHandler: commands,
            get displayedGraph() {
                return graphRef.value;
            },
            set displayedGraph(g: Graph | null) {
                graphRef.value = g;
            },
        };
        const scope = vue.effectScope();
        scope.run(() => useHistory(vue.toRef(vm, "displayedGraph"), commands));

        let handler: ReturnType<typeof provideTemporaryConnection>;
        const app = vue.createApp(
            vue.defineComponent({
                setup() {
                    providePlugin(vue.shallowRef(vm));
                    handler = provideTemporaryConnection();
                    return () => null;
                },
            }),
        );
        const el = document.createElement("div");
        document.body.appendChild(el);
        app.mount(el);

        const show = async (s: ReturnType<typeof setup>) => {
            vm.displayedGraph = s.graph;
            await vue.nextTick(); // let the history re-subscribe to the new graph
            commands.executeCommand(CLEAR_HISTORY_COMMAND);
        };

        // (a) happy path: shift+drag moves the bundle, one undo restores it
        {
            const s = setup();
            const { c1, c2 } = fanout(s);
            await show(s);

            handler!.hoveredOver(s.src.outputs.b);
            handler!.onMouseDown({ shiftKey: true } as MouseEvent);
            assert.ok(handler!.transferConnection.value);
            assert.equal(handler!.transferConnection.value!.from, s.src.outputs.b);
            assert.equal(handler!.transferConnection.value!.connections.length, 2);
            assert.ok(handler!.transferConnection.value!.connections.includes(c1));
            assert.ok(handler!.transferConnection.value!.connections.includes(c2));
            assert.equal(handler!.temporaryConnection.value, null);

            handler!.onMouseMove({ offsetX: 10, offsetY: 20 } as MouseEvent);
            assert.equal(handler!.transferConnection.value!.mx, 10);
            assert.equal(handler!.transferConnection.value!.my, 20);

            handler!.hoveredOver(s.dst.outputs.b);
            assert.equal(handler!.transferConnection.value!.status, TemporaryConnectionState.ALLOWED);
            handler!.onMouseUp();
            assert.equal(handler!.transferConnection.value, null);
            assert.equal(s.src.outputs.b.connectionCount, 0);
            assert.equal(s.dst.outputs.b.connectionCount, 2);
            assert.equal(c1.from, s.dst.outputs.b);
            assert.equal(c2.from, s.dst.outputs.b);
            assert.equal(c1.destructed, false);
            assert.equal(c2.destructed, false);

            assert.equal(commands.canExecuteCommand(UNDO_COMMAND), true);
            commands.executeCommand(UNDO_COMMAND);
            assert.equal(s.src.outputs.b.connectionCount, 2);
            assert.equal(s.dst.outputs.b.connectionCount, 0);
            commands.executeCommand(REDO_COMMAND);
            assert.equal(s.src.outputs.b.connectionCount, 0);
            assert.equal(s.dst.outputs.b.connectionCount, 2);

            // a new drag can start immediately after the previous one finished
            handler!.hoveredOver(s.dst.outputs.b);
            handler!.onMouseDown({ shiftKey: true } as MouseEvent);
            assert.ok(handler!.transferConnection.value);
            handler!.hoveredOver(s.src.outputs.b);
            handler!.onMouseUp();
            assert.equal(handler!.transferConnection.value, null);
            assert.equal(s.dst.outputs.b.connectionCount, 0);
            assert.equal(s.src.outputs.b.connectionCount, 2);
            // undo/redo recreates the connection objects, so look them up by id
            const c1Now = s.graph.connections.find((c: Connection) => c.id === c1.id)!;
            assert.equal(c1Now.from, s.src.outputs.b);
        }

        // (b) release on blank space: preview ends, graph untouched
        {
            const s = setup();
            fanout(s);
            await show(s);

            handler!.hoveredOver(s.src.outputs.b);
            handler!.onMouseDown({ shiftKey: true } as MouseEvent);
            assert.ok(handler!.transferConnection.value);
            handler!.hoveredOver(undefined);
            handler!.onMouseUp();
            assert.equal(handler!.transferConnection.value, null);
            assert.equal(s.src.outputs.b.connectionCount, 2);
            assert.equal(s.dst.outputs.b.connectionCount, 0);
            assert.equal(commands.canExecuteCommand(UNDO_COMMAND), false);
        }

        // (c) release on an input port: preview ends, graph untouched
        {
            const s = setup();
            fanout(s);
            await show(s);

            handler!.hoveredOver(s.src.outputs.b);
            handler!.onMouseDown({ shiftKey: true } as MouseEvent);
            handler!.hoveredOver(s.t1.inputs.input);
            assert.equal(handler!.transferConnection.value!.status, TemporaryConnectionState.NONE);
            handler!.onMouseUp();
            assert.equal(handler!.transferConnection.value, null);
            assert.equal(s.src.outputs.b.connectionCount, 2);
            assert.equal(commands.canExecuteCommand(UNDO_COMMAND), false);
        }

        // (d) cancel (Escape / pointercancel) ends the preview; a late release does nothing
        {
            const s = setup();
            fanout(s);
            await show(s);

            handler!.hoveredOver(s.src.outputs.b);
            handler!.onMouseDown({ shiftKey: true } as MouseEvent);
            assert.ok(handler!.transferConnection.value);
            handler!.cancelTransfer();
            assert.equal(handler!.transferConnection.value, null);
            handler!.hoveredOver(s.dst.outputs.b);
            handler!.onMouseUp();
            assert.equal(s.src.outputs.b.connectionCount, 2);
            assert.equal(s.dst.outputs.b.connectionCount, 0);
            assert.equal(commands.canExecuteCommand(UNDO_COMMAND), false);
        }

        // (e) changes to the source's connection set during the drag invalidate it
        {
            const s = setup();
            fanout(s);
            await show(s);

            handler!.hoveredOver(s.src.outputs.b);
            handler!.onMouseDown({ shiftKey: true } as MouseEvent);
            assert.ok(handler!.transferConnection.value);
            const extra = s.graph.addConnection(s.src.outputs.b, s.t3.inputs.input)!;
            assert.equal(handler!.transferConnection.value, null);
            handler!.hoveredOver(s.dst.outputs.b);
            handler!.onMouseUp();
            assert.equal(s.src.outputs.b.connectionCount, 3);
            assert.equal(s.dst.outputs.b.connectionCount, 0);

            handler!.hoveredOver(s.src.outputs.b);
            handler!.onMouseDown({ shiftKey: true } as MouseEvent);
            assert.ok(handler!.transferConnection.value);
            s.graph.removeConnection(extra);
            assert.equal(handler!.transferConnection.value, null);
            handler!.hoveredOver(s.dst.outputs.b);
            handler!.onMouseUp();
            assert.equal(s.src.outputs.b.connectionCount, 2);
            assert.equal(s.dst.outputs.b.connectionCount, 0);
        }

        // (f) removing the source's node during the drag invalidates it
        {
            const s = setup();
            fanout(s);
            await show(s);

            handler!.hoveredOver(s.src.outputs.b);
            handler!.onMouseDown({ shiftKey: true } as MouseEvent);
            assert.ok(handler!.transferConnection.value);
            s.graph.removeNode(s.src);
            assert.equal(handler!.transferConnection.value, null);
            handler!.hoveredOver(s.dst.outputs.b);
            handler!.onMouseUp();
            assert.equal(s.dst.outputs.b.connectionCount, 0);
        }

        // (f2) removing the source interface itself during the drag invalidates it
        {
            const DynNode = core.defineDynamicNode({
                type: "DynTransferNode",
                inputs: { drop: () => new core.NodeInterface("Drop", false) },
                outputs: {},
                onUpdate: (inputs: any) => ({
                    outputs: inputs.drop ? {} : { dynOut: () => new core.NodeInterface("DynOut", 0) },
                }),
            });
            const s = setup();
            const dyn = s.graph.addNode(new DynNode())!;
            const dynConn = s.graph.addConnection(dyn.outputs.dynOut, s.t1.inputs.input)!;
            await show(s);

            handler!.hoveredOver(dyn.outputs.dynOut);
            handler!.onMouseDown({ shiftKey: true } as MouseEvent);
            assert.ok(handler!.transferConnection.value);
            // the dynamic node removes its own output interface
            dyn.inputs.drop.value = true;
            assert.equal(handler!.transferConnection.value, null);
            assert.equal(dynConn.destructed, true); // removed together with the interface
            handler!.hoveredOver(s.dst.outputs.b);
            handler!.onMouseUp();
            assert.equal(s.dst.outputs.b.connectionCount, 0);
        }

        // (g) switching the displayed graph during the drag invalidates it; late release is a no-op
        {
            const s = setup();
            const other = setup();
            fanout(s);
            await show(s);

            handler!.hoveredOver(s.src.outputs.b);
            handler!.onMouseDown({ shiftKey: true } as MouseEvent);
            assert.ok(handler!.transferConnection.value);
            vm.displayedGraph = other.graph; // the guard watcher is synchronous
            assert.equal(handler!.transferConnection.value, null);
            await vue.nextTick();
            handler!.hoveredOver(s.dst.outputs.b);
            handler!.onMouseUp();
            assert.equal(s.src.outputs.b.connectionCount, 2);
            assert.equal(s.dst.outputs.b.connectionCount, 0);
            assert.equal(other.dst.outputs.b.connectionCount, 0);
        }

        // (h) the destination is re-validated at release time
        {
            const s = setup();
            fanout(s);
            await show(s);

            handler!.hoveredOver(s.src.outputs.b);
            handler!.onMouseDown({ shiftKey: true } as MouseEvent);
            handler!.hoveredOver(s.dst.outputs.b);
            assert.equal(handler!.transferConnection.value!.status, TemporaryConnectionState.ALLOWED);
            // the destination becomes invalid after the hover: this would be a duplicate
            const dup = s.graph.addConnection(s.dst.outputs.b, s.t1.inputs.input)!;
            assert.ok(handler!.transferConnection.value);
            handler!.onMouseUp();
            assert.equal(s.src.outputs.b.connectionCount, 2);
            assert.equal(s.dst.outputs.b.connectionCount, 1);
            assert.equal(dup.from, s.dst.outputs.b);
            assert.equal(dup.destructed, false);
        }

        // (i) normal dragging still works and does not start a transfer
        {
            const s = setup();
            fanout(s);
            await show(s);

            handler!.hoveredOver(s.dst.outputs.b);
            handler!.onMouseDown();
            assert.equal(handler!.transferConnection.value, null);
            assert.ok(handler!.temporaryConnection.value);
            handler!.hoveredOver(s.t3.inputs.input);
            assert.equal(handler!.temporaryConnection.value!.status, TemporaryConnectionState.ALLOWED);
            handler!.onMouseUp();
            assert.equal(handler!.temporaryConnection.value, null);
            assert.equal(s.dst.outputs.b.connectionCount, 1);
            assert.equal(s.t3.inputs.input.connectionCount, 1);

            // shift+drag on an input keeps the classic detach behaviour
            handler!.hoveredOver(s.t1.inputs.input);
            handler!.onMouseDown({ shiftKey: true } as MouseEvent);
            assert.equal(handler!.transferConnection.value, null);
            assert.ok(handler!.temporaryConnection.value);
            assert.equal(s.t1.inputs.input.connectionCount, 0);
            handler!.hoveredOver(undefined);
            handler!.onMouseUp();
            assert.equal(handler!.temporaryConnection.value, null);
        }

        app.unmount();
        el.remove();
        scope.stop();
    }
}
