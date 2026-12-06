import { useCommandHandler } from "../src/commands";
import { useSwitchGraph } from "../src/graph/switchGraph";
import { providePlugin } from "../src/utility/useViewModel";
import { provideTemporaryConnection } from "../src/editor/temporaryConnection";
import { TemporaryConnectionState } from "../src/connection/connection";
import {
    CLEAR_HISTORY_COMMAND,
    COMMIT_TRANSACTION_COMMAND,
    REDO_COMMAND,
    START_TRANSACTION_COMMAND,
    UNDO_COMMAND,
    useHistory,
} from "../src/history";

interface RunContext {
    assert: any;
    core: any;
    vue: any;
    load: (relativePath: string) => any;
}

export async function run({ assert, core, vue, load }: RunContext) {
    const TestNode = load("packages/core/test/TestNode.ts").default;
    const OutputNode = load("packages/core/test/OutputNode.ts").default;

    // Wires editor, displayed graph, command handler and history exactly like
    // useBaklava does, but without pulling in the .vue component modules.
    const createHarness = () => {
        const editorRef = vue.ref(new core.Editor());
        const mutableDisplayedGraph = vue.ref(null);
        const displayedGraph = vue.shallowReadonly(mutableDisplayedGraph);
        const { switchGraph } = useSwitchGraph(editorRef, mutableDisplayedGraph);
        const commandHandler = useCommandHandler();
        useHistory(displayedGraph, commandHandler);
        switchGraph(editorRef.value.graph);
        const viewModel = vue.reactive({
            editor: editorRef,
            displayedGraph,
            commandHandler,
            switchGraph,
        });
        providePlugin(vue.shallowRef(viewModel));
        let handler: ReturnType<typeof provideTemporaryConnection> | null = null;
        const app = vue.createApp({
            setup() {
                handler = provideTemporaryConnection();
                return () => vue.h("div");
            },
        });
        const root = document.createElement("div");
        document.body.appendChild(root);
        app.mount(root);
        const editor = viewModel.editor;
        const graph = editor.graph;
        const cleanup = () => {
            app.unmount();
            root.remove();
        };
        return { viewModel, editor, graph, handler: handler!, cleanup };
    };

    const addFanoutNodes = (graph: any) => {
        const source = graph.addNode(new TestNode());
        const destination = graph.addNode(new TestNode());
        const in1 = graph.addNode(new OutputNode());
        const in2 = graph.addNode(new OutputNode());
        return { source, destination, in1, in2 };
    };

    const startShiftDrag = (handler: any, intf: any) => {
        handler.hoveredOver(intf);
        handler.onMouseDown({ shiftKey: true });
    };

    const connectionIds = (graph: any) => graph.connections.map((c: any) => c.id).sort();

    // The graph stores connections behind Vue reactivity; reading endpoints
    // through the live (reactive) connection normalizes raw/proxy identity.
    const liveConnection = (graph: any, conn: any) => graph.connections.find((c: any) => c.id === conn.id);

    // ---------------------------------------------------------------------
    // Normal two-branch transfer driven through the Vue-mounted interaction,
    // destination's own connections stay untouched, single undo/redo.
    // ---------------------------------------------------------------------
    {
        const { viewModel, graph, handler, cleanup } = createHarness();
        const { source, destination, in1, in2 } = addFanoutNodes(graph);
        const in3 = graph.addNode(new OutputNode());

        viewModel.commandHandler.executeCommand(START_TRANSACTION_COMMAND);
        const c1 = graph.addConnection(source.outputs.b, in1.inputs.input);
        const c2 = graph.addConnection(source.outputs.b, in2.inputs.input);
        const existing = graph.addConnection(destination.outputs.b, in3.inputs.input);
        viewModel.commandHandler.executeCommand(COMMIT_TRANSACTION_COMMAND);
        viewModel.commandHandler.executeCommand(CLEAR_HISTORY_COMMAND);
        assert.equal(graph.connections.length, 3);
        assert.equal(viewModel.commandHandler.canExecuteCommand(UNDO_COMMAND), false);

        // start the shift-drag on the source output
        startShiftDrag(handler, source.outputs.b);
        const transfer: any = handler.outputTransfer.value;
        assert.ok(transfer, "transfer preview should be active");
        assert.equal(transfer.source, source.outputs.b);
        assert.deepEqual(transfer.connections.map((c: any) => c.id).sort(), [c1.id, c2.id].sort());
        assert.equal(transfer.status, TemporaryConnectionState.NONE);
        // the preview must not modify the graph
        assert.equal(graph.connections.length, 3);
        assert.equal(source.outputs.b.connectionCount, 2);

        // hover the destination output -> whole bundle becomes allowed
        handler.hoveredOver(destination.outputs.b);
        assert.equal(transfer.target, destination.outputs.b);
        assert.equal(transfer.status, TemporaryConnectionState.ALLOWED);

        handler.onMouseUp();
        assert.equal(handler.outputTransfer.value, null);
        assert.equal(graph.connections.length, 3);
        assert.equal(liveConnection(graph, c1).from, destination.outputs.b);
        assert.equal(liveConnection(graph, c2).from, destination.outputs.b);
        assert.equal(liveConnection(graph, c1).to, in1.inputs.input);
        assert.equal(liveConnection(graph, c2).to, in2.inputs.input);
        assert.deepEqual(connectionIds(graph), [c1.id, c2.id, existing.id].sort());
        assert.ok(graph.connections.includes(c1) && graph.connections.includes(c2));
        assert.ok(!c1.destructed && !c2.destructed && !existing.destructed);
        assert.equal(source.outputs.b.connectionCount, 0);
        assert.equal(destination.outputs.b.connectionCount, 3);
        assert.equal(in1.inputs.input.connectionCount, 1);
        assert.equal(in2.inputs.input.connectionCount, 1);
        assert.equal(in3.inputs.input.connectionCount, 1);
        // the destination's own connection was never touched
        assert.equal(liveConnection(graph, existing).from, destination.outputs.b);
        assert.equal(liveConnection(graph, existing).to, in3.inputs.input);

        // a single undo restores the whole bundle
        assert.equal(viewModel.commandHandler.canExecuteCommand(UNDO_COMMAND), true);
        viewModel.commandHandler.executeCommand(UNDO_COMMAND);
        assert.equal(graph.connections.length, 3);
        assert.equal(graph.connections.filter((c: any) => c.from === source.outputs.b).length, 2);
        assert.deepEqual(
            graph.connections
                .filter((c: any) => c.from === source.outputs.b)
                .map((c: any) => c.id)
                .sort(),
            [c1.id, c2.id].sort(),
        );
        assert.equal(source.outputs.b.connectionCount, 2);
        assert.equal(destination.outputs.b.connectionCount, 1);
        assert.equal(in1.inputs.input.connectionCount, 1);
        assert.equal(in2.inputs.input.connectionCount, 1);
        // destination's own connection survived undo as the identical object
        assert.ok(graph.connections.includes(existing));
        assert.equal(liveConnection(graph, existing).from, destination.outputs.b);
        assert.ok(!existing.destructed);

        // redo transfers the bundle again
        viewModel.commandHandler.executeCommand(REDO_COMMAND);
        assert.equal(graph.connections.length, 3);
        assert.equal(graph.connections.filter((c: any) => c.from === destination.outputs.b).length, 3);
        assert.deepEqual(connectionIds(graph), [c1.id, c2.id, existing.id].sort());
        assert.equal(source.outputs.b.connectionCount, 0);
        assert.equal(destination.outputs.b.connectionCount, 3);
        assert.ok(graph.connections.includes(existing));
        assert.ok(!existing.destructed);

        cleanup();
    }

    // ---------------------------------------------------------------------
    // When a plugin vetoes the second candidate, the first one stays untouched
    // ---------------------------------------------------------------------
    {
        const { viewModel, graph, cleanup } = createHarness();
        const { source, destination, in1, in2 } = addFanoutNodes(graph);
        const c1 = graph.addConnection(source.outputs.b, in1.inputs.input);
        const c2 = graph.addConnection(source.outputs.b, in2.inputs.input);
        viewModel.commandHandler.executeCommand(CLEAR_HISTORY_COMMAND);

        const token = Symbol("veto-second");
        graph.events.checkConnection.subscribe(token, (data: any, prevent: () => void) => {
            if (data.from === destination.outputs.b && data.to === in2.inputs.input) {
                prevent();
            }
        });
        const result = graph.transferOutputConnections(source.outputs.b, destination.outputs.b);
        graph.events.checkConnection.unsubscribe(token);

        assert.equal(result.ok, false);
        assert.equal(typeof result.reason, "string");
        assert.ok(result.reason.length > 0);
        // nothing was transferred: the whole bundle is rejected atomically
        assert.equal(graph.connections.length, 2);
        assert.equal(liveConnection(graph, c1).from, source.outputs.b);
        assert.equal(liveConnection(graph, c2).from, source.outputs.b);
        assert.ok(graph.connections.includes(c1) && graph.connections.includes(c2));
        assert.ok(!c1.destructed && !c2.destructed);
        assert.equal(source.outputs.b.connectionCount, 2);
        assert.equal(destination.outputs.b.connectionCount, 0);
        assert.equal(in1.inputs.input.connectionCount, 1);
        assert.equal(in2.inputs.input.connectionCount, 1);
        // a rejected transfer does not occupy the history
        assert.equal(viewModel.commandHandler.canExecuteCommand(UNDO_COMMAND), false);

        cleanup();
    }

    // ---------------------------------------------------------------------
    // The destination already has a connection to one of the inputs -> reject
    // ---------------------------------------------------------------------
    {
        const { graph, cleanup } = createHarness();
        const { source, destination, in1, in2 } = addFanoutNodes(graph);
        const c1 = graph.addConnection(source.outputs.b, in1.inputs.input);
        const c2 = graph.addConnection(source.outputs.b, in2.inputs.input);
        const existing = graph.addConnection(destination.outputs.b, in1.inputs.input);

        const result = graph.transferOutputConnections(source.outputs.b, destination.outputs.b);

        assert.equal(result.ok, false);
        assert.equal(typeof result.reason, "string");
        assert.ok(result.reason.length > 0);
        assert.equal(graph.connections.length, 3);
        assert.equal(liveConnection(graph, c1).from, source.outputs.b);
        assert.equal(liveConnection(graph, c2).from, source.outputs.b);
        assert.equal(liveConnection(graph, existing).from, destination.outputs.b);
        assert.ok(!c1.destructed && !c2.destructed && !existing.destructed);
        assert.equal(source.outputs.b.connectionCount, 2);
        assert.equal(destination.outputs.b.connectionCount, 1);
        assert.equal(in1.inputs.input.connectionCount, 2);

        cleanup();
    }

    // ---------------------------------------------------------------------
    // Subscribers observe the original graph during preflight and the
    // complete new graph in the connection notifications after the commit
    // ---------------------------------------------------------------------
    {
        const { graph, cleanup } = createHarness();
        const { source, destination, in1, in2 } = addFanoutNodes(graph);
        const c1 = graph.addConnection(source.outputs.b, in1.inputs.input);
        const c2 = graph.addConnection(source.outputs.b, in2.inputs.input);

        let checkConnectionCalls = 0;
        let beforeAddCalls = 0;
        let beforeRemoveCalls = 0;
        const removedPayloads: any[] = [];
        const addedPayloads: any[] = [];

        const assertOriginalGraph = () => {
            assert.equal(graph.connections.length, 2);
            assert.ok(graph.connections.every((c: any) => c.from === source.outputs.b));
            assert.equal(source.outputs.b.connectionCount, 2);
            assert.equal(destination.outputs.b.connectionCount, 0);
        };
        const assertTransferredGraph = () => {
            assert.equal(graph.connections.length, 2);
            assert.ok(graph.connections.every((c: any) => c.from === destination.outputs.b));
            assert.equal(source.outputs.b.connectionCount, 0);
            assert.equal(destination.outputs.b.connectionCount, 2);
            assert.equal(in1.inputs.input.connectionCount, 1);
            assert.equal(in2.inputs.input.connectionCount, 1);
        };

        const tokens = [Symbol("t1"), Symbol("t2"), Symbol("t3"), Symbol("t4"), Symbol("t5")];
        graph.events.checkConnection.subscribe(tokens[0], () => {
            checkConnectionCalls++;
            assertOriginalGraph();
        });
        graph.events.beforeAddConnection.subscribe(tokens[1], () => {
            beforeAddCalls++;
            assertOriginalGraph();
        });
        graph.events.beforeRemoveConnection.subscribe(tokens[2], () => {
            beforeRemoveCalls++;
            assertOriginalGraph();
        });
        graph.events.removeConnection.subscribe(tokens[3], (conn: any) => {
            removedPayloads.push(conn);
            assertTransferredGraph();
        });
        graph.events.addConnection.subscribe(tokens[4], (conn: any) => {
            addedPayloads.push(conn);
            assertTransferredGraph();
        });

        const result = graph.transferOutputConnections(source.outputs.b, destination.outputs.b);
        tokens.forEach((t, i) => {
            const events = graph.events as any;
            events[
                [
                    "checkConnection",
                    "beforeAddConnection",
                    "beforeRemoveConnection",
                    "removeConnection",
                    "addConnection",
                ][i]
            ].unsubscribe(t);
        });

        assert.equal(result.ok, true);
        assert.equal(result.reason, null);
        assert.equal(checkConnectionCalls, 2);
        assert.equal(beforeAddCalls, 2);
        assert.equal(beforeRemoveCalls, 2);
        // every migrated connection is notified once with remove and once with add
        assert.equal(removedPayloads.length, 2);
        assert.equal(addedPayloads.length, 2);
        // the remove notification carries the old endpoints ...
        assert.ok(removedPayloads.every((c) => c.from === source.outputs.b));
        assert.deepEqual(removedPayloads.map((c) => c.id).sort(), [c1.id, c2.id].sort());
        // ... while the add notification carries the retained connection objects
        assert.deepEqual(addedPayloads.map((c: any) => c.id).sort(), [c1.id, c2.id].sort());
        assert.ok(addedPayloads.every((c: any) => c.from === destination.outputs.b));
        assert.ok(addedPayloads.every((c: any) => graph.connections.includes(c)));
        assert.ok(graph.connections.includes(c1) && graph.connections.includes(c2));
        assert.ok(!c1.destructed && !c2.destructed);
        assertTransferredGraph();

        cleanup();
    }

    // ---------------------------------------------------------------------
    // Argument validation: input interfaces, foreign graphs and removed
    // interfaces are rejected; same interface / empty fanout are no-ops
    // ---------------------------------------------------------------------
    {
        const { graph, cleanup } = createHarness();
        const { source, destination, in1 } = addFanoutNodes(graph);
        const c1 = graph.addConnection(source.outputs.b, in1.inputs.input);

        // input interface as source
        let result = graph.transferOutputConnections(in1.inputs.input, destination.outputs.b);
        assert.equal(result.ok, false);
        assert.equal(typeof result.reason, "string");
        // input interface as destination
        result = graph.transferOutputConnections(source.outputs.b, in1.inputs.input);
        assert.equal(result.ok, false);
        assert.equal(typeof result.reason, "string");
        // interface of a node in a different graph
        const otherEditor = new core.Editor();
        const otherNode = otherEditor.graph.addNode(new TestNode());
        result = graph.transferOutputConnections(source.outputs.b, otherNode.outputs.b);
        assert.equal(result.ok, false);
        assert.equal(typeof result.reason, "string");
        // interface whose node was removed from the graph
        const removedNode = graph.addNode(new TestNode());
        const removedOutput = removedNode.outputs.b;
        graph.removeNode(removedNode);
        result = graph.transferOutputConnections(removedOutput, destination.outputs.b);
        assert.equal(result.ok, false);
        assert.equal(typeof result.reason, "string");

        // same interface: success without changes
        result = graph.transferOutputConnections(source.outputs.b, source.outputs.b);
        assert.deepEqual(result, { ok: true, reason: null });
        // source without connections: success without changes
        const emptyNode = graph.addNode(new TestNode());
        result = graph.transferOutputConnections(emptyNode.outputs.b, destination.outputs.b);
        assert.deepEqual(result, { ok: true, reason: null });

        assert.equal(graph.connections.length, 1);
        assert.equal(liveConnection(graph, c1).from, source.outputs.b);
        assert.ok(!c1.destructed);
        assert.equal(source.outputs.b.connectionCount, 1);
        assert.equal(destination.outputs.b.connectionCount, 0);

        cleanup();
    }

    // ---------------------------------------------------------------------
    // A drag is invalidated when the source's connections change while
    // dragging or when the displayed graph is switched; a late release
    // afterwards must not transfer anything
    // ---------------------------------------------------------------------
    {
        const { viewModel, editor, graph, handler, cleanup } = createHarness();
        const { source, destination, in1, in2 } = addFanoutNodes(graph);
        const in3 = graph.addNode(new OutputNode());
        const c1 = graph.addConnection(source.outputs.b, in1.inputs.input);
        graph.addConnection(source.outputs.b, in2.inputs.input);

        // (a) adding a connection to the source invalidates the drag
        startShiftDrag(handler, source.outputs.b);
        assert.ok(handler.outputTransfer.value);
        graph.addConnection(source.outputs.b, in3.inputs.input);
        assert.equal(handler.outputTransfer.value, null);
        handler.hoveredOver(destination.outputs.b);
        handler.onMouseUp();
        assert.equal(graph.connections.filter((c: any) => c.from === destination.outputs.b).length, 0);
        assert.equal(source.outputs.b.connectionCount, 3);
        // a new drag can be started immediately
        startShiftDrag(handler, source.outputs.b);
        assert.ok(handler.outputTransfer.value);
        assert.equal(handler.outputTransfer.value!.connections.length, 3);
        handler.cancelOutputTransfer();
        assert.equal(handler.outputTransfer.value, null);

        // (b) removing a connection from the source invalidates the drag
        startShiftDrag(handler, source.outputs.b);
        assert.ok(handler.outputTransfer.value);
        graph.removeConnection(c1);
        assert.equal(handler.outputTransfer.value, null);
        handler.hoveredOver(destination.outputs.b);
        handler.onMouseUp();
        assert.equal(graph.connections.filter((c: any) => c.from === destination.outputs.b).length, 0);
        assert.equal(source.outputs.b.connectionCount, 2);

        // (c) switching the displayed graph invalidates the drag,
        // a late release afterwards must not transfer anything
        startShiftDrag(handler, source.outputs.b);
        assert.ok(handler.outputTransfer.value);
        const template = new core.GraphTemplate({ nodes: [], connections: [] }, editor);
        editor.addGraphTemplate(template);
        viewModel.switchGraph(template);
        assert.notEqual(viewModel.displayedGraph, graph);
        assert.equal(handler.outputTransfer.value, null);
        handler.hoveredOver(destination.outputs.b);
        handler.onMouseUp();
        assert.equal(graph.connections.filter((c: any) => c.from === destination.outputs.b).length, 0);
        assert.equal(source.outputs.b.connectionCount, 2);
        // back on the original graph the next drag works immediately
        viewModel.switchGraph(editor.graph);
        assert.equal(viewModel.displayedGraph, graph);
        startShiftDrag(handler, source.outputs.b);
        assert.ok(handler.outputTransfer.value);
        handler.cancelOutputTransfer();

        cleanup();
    }

    // ---------------------------------------------------------------------
    // Cancellations (blank area, Escape, pointercancel) and rejections do not
    // touch the graph or the history; the normal drag interaction is unchanged
    // ---------------------------------------------------------------------
    {
        const { viewModel, graph, handler, cleanup } = createHarness();
        const { source, destination, in1, in2 } = addFanoutNodes(graph);
        const c1 = graph.addConnection(source.outputs.b, in1.inputs.input);
        viewModel.commandHandler.executeCommand(CLEAR_HISTORY_COMMAND);

        // normal drag without shift still starts a regular temporary connection
        handler.hoveredOver(source.outputs.b);
        handler.onMouseDown({ shiftKey: false });
        assert.equal(handler.outputTransfer.value, null);
        assert.ok(handler.temporaryConnection.value);
        handler.hoveredOver(undefined);
        handler.onMouseUp();
        assert.equal(handler.temporaryConnection.value, null);

        // shift+drag on an input interface falls back to the normal interaction
        handler.hoveredOver(in2.inputs.input);
        handler.onMouseDown({ shiftKey: true });
        assert.equal(handler.outputTransfer.value, null);
        assert.ok(handler.temporaryConnection.value);
        handler.hoveredOver(undefined);
        handler.onMouseUp();
        assert.equal(handler.temporaryConnection.value, null);

        // releasing over blank space cancels
        startShiftDrag(handler, source.outputs.b);
        assert.ok(handler.outputTransfer.value);
        handler.hoveredOver(undefined);
        handler.onMouseUp();
        assert.equal(handler.outputTransfer.value, null);

        // Escape cancels
        startShiftDrag(handler, source.outputs.b);
        assert.ok(handler.outputTransfer.value);
        handler.cancelOutputTransfer();
        assert.equal(handler.outputTransfer.value, null);
        handler.onMouseUp();

        // pointercancel cancels
        startShiftDrag(handler, source.outputs.b);
        assert.ok(handler.outputTransfer.value);
        handler.onPointerCancel();
        assert.equal(handler.outputTransfer.value, null);
        handler.onMouseUp();

        // releasing over an input interface (not a valid output) cancels
        startShiftDrag(handler, source.outputs.b);
        assert.ok(handler.outputTransfer.value);
        handler.hoveredOver(in2.inputs.input);
        handler.onMouseUp();
        assert.equal(handler.outputTransfer.value, null);

        // a rejected transfer (plugin veto) does not occupy the history either
        const token = Symbol("veto-all");
        graph.events.checkConnection.subscribe(token, (data: any, prevent: () => void) => {
            if (data.from === destination.outputs.b) {
                prevent();
            }
        });
        startShiftDrag(handler, source.outputs.b);
        assert.ok(handler.outputTransfer.value);
        handler.hoveredOver(destination.outputs.b);
        assert.equal(handler.outputTransfer.value!.status, TemporaryConnectionState.FORBIDDEN);
        handler.onMouseUp();
        graph.events.checkConnection.unsubscribe(token);
        assert.equal(handler.outputTransfer.value, null);

        assert.equal(graph.connections.length, 1);
        assert.equal(liveConnection(graph, c1).from, source.outputs.b);
        assert.ok(!c1.destructed);
        assert.equal(source.outputs.b.connectionCount, 1);
        assert.equal(destination.outputs.b.connectionCount, 0);
        assert.equal(viewModel.commandHandler.canExecuteCommand(UNDO_COMMAND), false);

        cleanup();
    }
}
