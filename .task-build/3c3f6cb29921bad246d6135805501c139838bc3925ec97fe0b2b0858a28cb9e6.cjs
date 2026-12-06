"use strict";
var __defProp = Object.defineProperty;
var __getOwnPropDesc = Object.getOwnPropertyDescriptor;
var __getOwnPropNames = Object.getOwnPropertyNames;
var __hasOwnProp = Object.prototype.hasOwnProperty;
var __export = (target, all) => {
  for (var name in all)
    __defProp(target, name, { get: all[name], enumerable: true });
};
var __copyProps = (to, from, except, desc) => {
  if (from && typeof from === "object" || typeof from === "function") {
    for (let key of __getOwnPropNames(from))
      if (!__hasOwnProp.call(to, key) && key !== except)
        __defProp(to, key, { get: () => from[key], enumerable: !(desc = __getOwnPropDesc(from, key)) || desc.enumerable });
  }
  return to;
};
var __toCommonJS = (mod) => __copyProps(__defProp({}, "__esModule", { value: true }), mod);

// packages/renderer-vue/test/output-transfer.ts
var output_transfer_exports = {};
__export(output_transfer_exports, {
  run: () => run
});
module.exports = __toCommonJS(output_transfer_exports);

// packages/renderer-vue/src/commands/index.ts
var import_vue5 = require("vue");

// packages/renderer-vue/src/commands/hotkeyHandler.ts
var import_vue4 = require("vue");

// packages/renderer-vue/src/utility/isInputElements.ts
var INPUT_ELEMENT_TAGS = ["INPUT", "TEXTAREA", "SELECT"];
function isInputElement(el) {
  return INPUT_ELEMENT_TAGS.includes(el.tagName);
}

// packages/renderer-vue/src/utility/useDragMove.ts
var import_vue2 = require("vue");

// packages/renderer-vue/src/utility/useGraph.ts
var import_vue = require("vue");

// packages/renderer-vue/src/utility/useViewModel.ts
var viewModelRef = null;
function providePlugin(viewModel) {
  viewModelRef = viewModel;
}
function useViewModel() {
  if (!viewModelRef) {
    throw new Error("providePlugin() must be called before usePlugin()");
  }
  return {
    viewModel: viewModelRef
  };
}

// packages/renderer-vue/src/utility/useGraph.ts
function useGraph() {
  const { viewModel } = useViewModel();
  return {
    graph: (0, import_vue.toRef)(viewModel.value, "displayedGraph"),
    switchGraph: viewModel.value.switchGraph
  };
}

// packages/renderer-vue/src/utility/useNodeCategories.ts
var import_vue3 = require("vue");
var import_core = require("/Volumes/UserFBWorkspace/questions/FS6BE1B20717E7U68622/attempts/20261206T162208487180Z/repo/.task-build/cc3a91f6101e3f1d53882392c6174f3120c05f6221f8e1677f1a5234e1b264c4.cjs");

// packages/renderer-vue/src/commands/hotkeyHandler.ts
function useHotkeyHandler(executeCommand) {
  const pressedKeys = (0, import_vue4.ref)([]);
  const handlers = (0, import_vue4.ref)([]);
  const handleKeyDown = (ev) => {
    if (!pressedKeys.value.includes(ev.key)) {
      pressedKeys.value.push(ev.key);
    }
    if (document.activeElement && isInputElement(document.activeElement)) {
      return;
    }
    handlers.value.forEach((h) => {
      if (h.keys.every((k) => pressedKeys.value.includes(k))) {
        if (h.options?.preventDefault) {
          ev.preventDefault();
        }
        if (h.options?.stopPropagation) {
          ev.stopPropagation();
        }
        executeCommand(h.commandName);
      }
    });
  };
  const handleKeyUp = (ev) => {
    const index = pressedKeys.value.indexOf(ev.key);
    if (index >= 0) {
      pressedKeys.value.splice(index, 1);
    }
  };
  const registerHotkey = (keys, commandName, options) => {
    handlers.value.push({ keys, commandName, options });
  };
  return { pressedKeys, handleKeyDown, handleKeyUp, registerHotkey };
}

// packages/renderer-vue/src/commands/index.ts
var useCommandHandler = () => {
  const commands = (0, import_vue5.ref)(/* @__PURE__ */ new Map());
  const hasCommand = (name) => commands.value.has(name);
  const registerCommand = (name, command) => {
    if (commands.value.has(name)) {
      throw new Error(`Command "${name}" already exists`);
    }
    commands.value.set(name, command);
  };
  const executeCommand = (name, throwOnNonexisting = false, ...args) => {
    if (!commands.value.has(name)) {
      if (throwOnNonexisting) {
        throw new Error(`[CommandHandler] Command ${name} not registered`);
      } else {
        return;
      }
    }
    return commands.value.get(name).execute(...args);
  };
  const canExecuteCommand = (name, throwOnNonexisting = false, ...args) => {
    if (!commands.value.has(name)) {
      if (throwOnNonexisting) {
        throw new Error(`[CommandHandler] Command ${name} not registered`);
      } else {
        return false;
      }
    }
    return commands.value.get(name).canExecute(args);
  };
  const hotkeyHandler = useHotkeyHandler(executeCommand);
  return (0, import_vue5.reactive)({ hasCommand, registerCommand, executeCommand, canExecuteCommand, ...hotkeyHandler });
};

// packages/renderer-vue/src/graph/switchGraph.ts
var import_core2 = require("/Volumes/UserFBWorkspace/questions/FS6BE1B20717E7U68622/attempts/20261206T162208487180Z/repo/.task-build/cc3a91f6101e3f1d53882392c6174f3120c05f6221f8e1677f1a5234e1b264c4.cjs");
var isTemplate = (g) => !(g instanceof import_core2.Graph);
function useSwitchGraph(editor, displayedGraph) {
  const switchGraph = (newGraph) => {
    let newGraphInstance;
    if (!isTemplate(newGraph)) {
      if (newGraph !== editor.value.graph) {
        throw new Error(
          "Can only switch using 'Graph' instance when it is the root graph. Otherwise a 'GraphTemplate' must be used."
        );
      }
      newGraphInstance = newGraph;
    } else {
      newGraphInstance = new import_core2.Graph(editor.value);
      newGraph.createGraph(newGraphInstance);
    }
    if (displayedGraph.value && displayedGraph.value !== editor.value.graph) {
      displayedGraph.value.destroy();
    }
    newGraphInstance.panning = newGraphInstance.panning ?? newGraph.panning ?? { x: 0, y: 0 };
    newGraphInstance.scaling = newGraphInstance.scaling ?? newGraph.scaling ?? 1;
    newGraphInstance.selectedNodes = newGraphInstance.selectedNodes ?? [];
    newGraphInstance.sidebar = newGraphInstance.sidebar ?? { visible: false, nodeId: "", optionName: "" };
    displayedGraph.value = newGraphInstance;
  };
  return { switchGraph };
}

// packages/renderer-vue/src/editor/temporaryConnection.ts
var import_vue7 = require("vue");

// packages/renderer-vue/src/history/index.ts
var import_vue6 = require("vue");

// packages/renderer-vue/src/history/nodeStep.ts
var NodeStep = class {
  constructor(type, data) {
    this.type = type;
    if (type === "addNode") {
      this.nodeId = data;
    } else {
      this.nodeState = data;
    }
  }
  undo(graph) {
    if (this.type === "addNode") {
      this.removeNode(graph);
    } else {
      this.addNode(graph);
    }
  }
  redo(graph) {
    if (this.type === "addNode" && this.nodeState) {
      this.addNode(graph);
    } else if (this.type === "removeNode" && this.nodeId) {
      this.removeNode(graph);
    }
  }
  addNode(graph) {
    const nodeType = graph.editor.nodeTypes.get(this.nodeState.type);
    if (!nodeType) {
      return;
    }
    const n = new nodeType.type();
    graph.addNode(n);
    n.load(this.nodeState);
    this.nodeId = n.id;
  }
  removeNode(graph) {
    const node = graph.nodes.find((n) => n.id === this.nodeId);
    if (!node) {
      return;
    }
    this.nodeState = node.save();
    graph.removeNode(node);
  }
};

// packages/renderer-vue/src/history/connectionStep.ts
var ConnectionStep = class {
  constructor(type, data) {
    this.type = type;
    if (type === "addConnection") {
      this.connectionId = data;
    } else {
      const d = data;
      this.connectionState = {
        id: d.id,
        from: d.from.id,
        to: d.to.id
      };
    }
  }
  undo(graph) {
    if (this.type === "addConnection") {
      this.removeConnection(graph);
    } else {
      this.addConnection(graph);
    }
  }
  redo(graph) {
    if (this.type === "addConnection" && this.connectionState) {
      this.addConnection(graph);
    } else if (this.type === "removeConnection" && this.connectionId) {
      this.removeConnection(graph);
    }
  }
  addConnection(graph) {
    const fromIntf = graph.findNodeInterface(this.connectionState.from);
    const toIntf = graph.findNodeInterface(this.connectionState.to);
    if (!fromIntf || !toIntf) {
      return;
    }
    const connection = graph.addConnection(fromIntf, toIntf);
    if (connection) {
      connection.id = this.connectionState.id;
    }
    this.connectionId = connection?.id;
  }
  removeConnection(graph) {
    const connection = graph.connections.find((c) => c.id === this.connectionId);
    if (!connection) {
      return;
    }
    this.connectionState = {
      id: connection.id,
      from: connection.from.id,
      to: connection.to.id
    };
    graph.removeConnection(connection);
  }
};

// packages/renderer-vue/src/history/transactionStep.ts
var TransactionStep = class {
  constructor(steps) {
    this.type = "transaction";
    if (steps.length === 0) {
      throw new Error("Can't create a transaction with no steps");
    }
    this.steps = steps;
  }
  undo(graph) {
    for (let i = this.steps.length - 1; i >= 0; i--) {
      this.steps[i].undo(graph);
    }
  }
  redo(graph) {
    for (let i = 0; i < this.steps.length; i++) {
      this.steps[i].redo(graph);
    }
  }
};

// packages/renderer-vue/src/history/index.ts
var UNDO_COMMAND = "UNDO";
var REDO_COMMAND = "REDO";
var START_TRANSACTION_COMMAND = "START_TRANSACTION";
var COMMIT_TRANSACTION_COMMAND = "COMMIT_TRANSACTION";
var CLEAR_HISTORY_COMMAND = "CLEAR_HISTORY";
function useHistory(graph, commandHandler) {
  const token = Symbol("HistoryToken");
  const maxSteps = (0, import_vue6.ref)(200);
  const steps = (0, import_vue6.ref)([]);
  const changeBySelf = (0, import_vue6.ref)(false);
  const currentIndex = (0, import_vue6.ref)(-1);
  const activeTransaction = (0, import_vue6.ref)(false);
  const transactionSteps = (0, import_vue6.ref)([]);
  const addStep = (step) => {
    if (changeBySelf.value) {
      return;
    }
    if (activeTransaction.value) {
      transactionSteps.value.push(step);
    } else {
      if (currentIndex.value !== steps.value.length - 1) {
        steps.value = steps.value.slice(0, currentIndex.value + 1);
      }
      steps.value.push(step);
      while (steps.value.length > maxSteps.value) {
        steps.value.shift();
      }
      currentIndex.value = steps.value.length - 1;
    }
  };
  const startTransaction = () => {
    activeTransaction.value = true;
  };
  const commitTransaction = () => {
    activeTransaction.value = false;
    if (transactionSteps.value.length > 0) {
      addStep(new TransactionStep(transactionSteps.value));
      transactionSteps.value = [];
    }
  };
  const canUndo = () => steps.value.length !== 0 && currentIndex.value !== -1;
  const undo = () => {
    if (!canUndo()) {
      return;
    }
    changeBySelf.value = true;
    steps.value[currentIndex.value--].undo(graph.value);
    changeBySelf.value = false;
  };
  const canRedo = () => steps.value.length !== 0 && currentIndex.value < steps.value.length - 1;
  const redo = () => {
    if (!canRedo()) {
      return;
    }
    changeBySelf.value = true;
    steps.value[++currentIndex.value].redo(graph.value);
    changeBySelf.value = false;
  };
  const clear = () => {
    steps.value = [];
    currentIndex.value = -1;
  };
  (0, import_vue6.watch)(
    graph,
    (newGraph, oldGraph) => {
      if (oldGraph) {
        oldGraph.events.addNode.unsubscribe(token);
        oldGraph.events.removeNode.unsubscribe(token);
        oldGraph.events.addConnection.unsubscribe(token);
        oldGraph.events.removeConnection.unsubscribe(token);
      }
      if (newGraph) {
        newGraph.events.addNode.subscribe(token, (node) => {
          addStep(new NodeStep("addNode", node.id));
        });
        newGraph.events.removeNode.subscribe(token, (node) => {
          addStep(new NodeStep("removeNode", node.save()));
        });
        newGraph.events.addConnection.subscribe(token, (conn) => {
          addStep(new ConnectionStep("addConnection", conn.id));
        });
        newGraph.events.removeConnection.subscribe(token, (conn) => {
          addStep(new ConnectionStep("removeConnection", conn));
        });
      }
    },
    { immediate: true }
  );
  commandHandler.registerCommand(UNDO_COMMAND, {
    canExecute: canUndo,
    execute: undo
  });
  commandHandler.registerCommand(REDO_COMMAND, {
    canExecute: canRedo,
    execute: redo
  });
  commandHandler.registerCommand(START_TRANSACTION_COMMAND, {
    canExecute: () => !activeTransaction.value,
    execute: startTransaction
  });
  commandHandler.registerCommand(COMMIT_TRANSACTION_COMMAND, {
    canExecute: () => activeTransaction.value,
    execute: commitTransaction
  });
  commandHandler.registerCommand(CLEAR_HISTORY_COMMAND, {
    canExecute: () => steps.value.length > 0,
    execute: clear
  });
  commandHandler.registerHotkey(["Control", "z"], UNDO_COMMAND);
  commandHandler.registerHotkey(["Control", "y"], REDO_COMMAND);
  return (0, import_vue6.reactive)({
    maxSteps
  });
}

// packages/renderer-vue/src/editor/temporaryConnection.ts
var TEMPORARY_CONNECTION_HANDLER_INJECTION_SYMBOL = Symbol();
function provideTemporaryConnection() {
  const { graph } = useGraph();
  const { viewModel } = useViewModel();
  const temporaryConnection = (0, import_vue7.ref)(null);
  const hoveringOver = (0, import_vue7.ref)(null);
  const outputTransfer = (0, import_vue7.ref)(null);
  const outputTransferToken = Symbol("OutputTransferToken");
  let outputTransferGraph = null;
  let stopOutputTransferGraphWatch = null;
  const onMouseMove = (ev) => {
    if (temporaryConnection.value) {
      temporaryConnection.value.mx = ev.offsetX / graph.value.scaling - graph.value.panning.x;
      temporaryConnection.value.my = ev.offsetY / graph.value.scaling - graph.value.panning.y;
    }
    if (outputTransfer.value) {
      outputTransfer.value.mx = ev.offsetX / graph.value.scaling - graph.value.panning.x;
      outputTransfer.value.my = ev.offsetY / graph.value.scaling - graph.value.panning.y;
    }
  };
  const onMouseDown = (ev) => {
    if (hoveringOver.value) {
      if (temporaryConnection.value || outputTransfer.value) {
        return;
      }
      if (ev?.shiftKey && hoveringOver.value.isInput === false) {
        startOutputTransfer(hoveringOver.value);
        return;
      }
      const connection = graph.value.connections.find((c) => c.to === hoveringOver.value);
      if (hoveringOver.value.isInput && connection) {
        temporaryConnection.value = {
          status: 0 /* NONE */,
          from: connection.from
        };
        graph.value.removeConnection(connection);
      } else {
        temporaryConnection.value = {
          status: 0 /* NONE */,
          from: hoveringOver.value
        };
      }
      temporaryConnection.value.mx = void 0;
      temporaryConnection.value.my = void 0;
    }
  };
  const onMouseUp = () => {
    if (outputTransfer.value) {
      const transfer = outputTransfer.value;
      const transferGraph = outputTransferGraph;
      const target = hoveringOver.value && hoveringOver.value.isInput === false ? hoveringOver.value : void 0;
      endOutputTransfer();
      if (target) {
        viewModel.value.commandHandler.executeCommand(START_TRANSACTION_COMMAND);
        transferGraph.transferOutputConnections(transfer.source, target);
        viewModel.value.commandHandler.executeCommand(COMMIT_TRANSACTION_COMMAND);
      }
      return;
    }
    if (temporaryConnection.value && hoveringOver.value) {
      if (temporaryConnection.value.from === hoveringOver.value) {
        return;
      }
      graph.value.addConnection(temporaryConnection.value.from, temporaryConnection.value.to);
    }
    temporaryConnection.value = null;
  };
  const onPointerCancel = () => {
    cancelOutputTransfer();
  };
  const hoveredOver = (ni) => {
    hoveringOver.value = ni ?? null;
    if (outputTransfer.value) {
      updateOutputTransferTarget();
    } else if (ni && temporaryConnection.value) {
      temporaryConnection.value.to = ni;
      const checkConnectionResult = graph.value.checkConnection(
        temporaryConnection.value.from,
        temporaryConnection.value.to
      );
      temporaryConnection.value.status = checkConnectionResult.connectionAllowed ? 1 /* ALLOWED */ : 2 /* FORBIDDEN */;
      if (checkConnectionResult.connectionAllowed) {
        const ids = checkConnectionResult.connectionsInDanger.map((c) => c.id);
        graph.value.connections.forEach((c) => {
          if (ids.includes(c.id)) {
            c.isInDanger = true;
          }
        });
      }
    } else if (!ni && temporaryConnection.value) {
      temporaryConnection.value.to = void 0;
      temporaryConnection.value.status = 0 /* NONE */;
      graph.value.connections.forEach((c) => {
        c.isInDanger = false;
      });
    }
  };
  const startOutputTransfer = (source) => {
    const g = graph.value;
    outputTransferGraph = g;
    outputTransfer.value = {
      source,
      connections: g.connections.filter((c) => c.from === source),
      target: void 0,
      status: 0 /* NONE */,
      mx: void 0,
      my: void 0
    };
    g.events.addConnection.subscribe(outputTransferToken, invalidateOnSourceConnectionChange);
    g.events.removeConnection.subscribe(outputTransferToken, invalidateOnSourceConnectionChange);
    g.events.removeNode.subscribe(outputTransferToken, invalidateOnNodeRemoved);
    g.nodeEvents.removeOutput.subscribe(outputTransferToken, invalidateOnOutputRemoved);
    stopOutputTransferGraphWatch = (0, import_vue7.watch)(graph, () => cancelOutputTransfer(), { flush: "sync" });
  };
  const endOutputTransfer = () => {
    if (outputTransferGraph) {
      outputTransferGraph.events.addConnection.unsubscribe(outputTransferToken);
      outputTransferGraph.events.removeConnection.unsubscribe(outputTransferToken);
      outputTransferGraph.events.removeNode.unsubscribe(outputTransferToken);
      outputTransferGraph.nodeEvents.removeOutput.unsubscribe(outputTransferToken);
      outputTransferGraph = null;
    }
    if (stopOutputTransferGraphWatch) {
      stopOutputTransferGraphWatch();
      stopOutputTransferGraphWatch = null;
    }
    outputTransfer.value = null;
  };
  const cancelOutputTransfer = () => {
    endOutputTransfer();
  };
  const invalidateOnSourceConnectionChange = (c) => {
    if (outputTransfer.value && c.from === outputTransfer.value.source) {
      cancelOutputTransfer();
    }
  };
  const invalidateOnNodeRemoved = (node) => {
    if (outputTransfer.value && node.id === outputTransfer.value.source.nodeId) {
      cancelOutputTransfer();
    }
  };
  const invalidateOnOutputRemoved = (intf) => {
    if (outputTransfer.value && intf === outputTransfer.value.source) {
      cancelOutputTransfer();
    }
  };
  const updateOutputTransferTarget = () => {
    const transfer = outputTransfer.value;
    if (!transfer) {
      return;
    }
    const ni = hoveringOver.value;
    transfer.target = ni && ni.isInput === false ? ni : void 0;
    transfer.status = getOutputTransferStatus(transfer);
  };
  const getOutputTransferStatus = (transfer) => {
    const target = transfer.target;
    if (!target || target === transfer.source) {
      return 0 /* NONE */;
    }
    const allowed = transfer.connections.every((connection) => {
      const result = graph.value.checkConnection(target, connection.to);
      return result.connectionAllowed && result.connectionsInDanger.every((c) => transfer.connections.some((t) => t.id === c.id));
    });
    return allowed ? 1 /* ALLOWED */ : 2 /* FORBIDDEN */;
  };
  (0, import_vue7.provide)(TEMPORARY_CONNECTION_HANDLER_INJECTION_SYMBOL, {
    temporaryConnection,
    outputTransfer,
    hoveredOver
  });
  return {
    temporaryConnection,
    outputTransfer,
    onMouseMove,
    onMouseDown,
    onMouseUp,
    onPointerCancel,
    hoveredOver,
    cancelOutputTransfer
  };
}

// packages/renderer-vue/test/output-transfer.ts
async function run({ assert, core, vue, load }) {
  const TestNode = load("packages/core/test/TestNode.ts").default;
  const OutputNode = load("packages/core/test/OutputNode.ts").default;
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
      switchGraph
    });
    providePlugin(vue.shallowRef(viewModel));
    let handler = null;
    const app = vue.createApp({
      setup() {
        handler = provideTemporaryConnection();
        return () => vue.h("div");
      }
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
    return { viewModel, editor, graph, handler, cleanup };
  };
  const addFanoutNodes = (graph) => {
    const source = graph.addNode(new TestNode());
    const destination = graph.addNode(new TestNode());
    const in1 = graph.addNode(new OutputNode());
    const in2 = graph.addNode(new OutputNode());
    return { source, destination, in1, in2 };
  };
  const startShiftDrag = (handler, intf) => {
    handler.hoveredOver(intf);
    handler.onMouseDown({ shiftKey: true });
  };
  const connectionIds = (graph) => graph.connections.map((c) => c.id).sort();
  const liveConnection = (graph, conn) => graph.connections.find((c) => c.id === conn.id);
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
    startShiftDrag(handler, source.outputs.b);
    const transfer = handler.outputTransfer.value;
    assert.ok(transfer, "transfer preview should be active");
    assert.equal(transfer.source, source.outputs.b);
    assert.deepEqual(transfer.connections.map((c) => c.id).sort(), [c1.id, c2.id].sort());
    assert.equal(transfer.status, 0 /* NONE */);
    assert.equal(graph.connections.length, 3);
    assert.equal(source.outputs.b.connectionCount, 2);
    handler.hoveredOver(destination.outputs.b);
    assert.equal(transfer.target, destination.outputs.b);
    assert.equal(transfer.status, 1 /* ALLOWED */);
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
    assert.equal(liveConnection(graph, existing).from, destination.outputs.b);
    assert.equal(liveConnection(graph, existing).to, in3.inputs.input);
    assert.equal(viewModel.commandHandler.canExecuteCommand(UNDO_COMMAND), true);
    viewModel.commandHandler.executeCommand(UNDO_COMMAND);
    assert.equal(graph.connections.length, 3);
    assert.equal(graph.connections.filter((c) => c.from === source.outputs.b).length, 2);
    assert.deepEqual(
      graph.connections.filter((c) => c.from === source.outputs.b).map((c) => c.id).sort(),
      [c1.id, c2.id].sort()
    );
    assert.equal(source.outputs.b.connectionCount, 2);
    assert.equal(destination.outputs.b.connectionCount, 1);
    assert.equal(in1.inputs.input.connectionCount, 1);
    assert.equal(in2.inputs.input.connectionCount, 1);
    assert.ok(graph.connections.includes(existing));
    assert.equal(liveConnection(graph, existing).from, destination.outputs.b);
    assert.ok(!existing.destructed);
    viewModel.commandHandler.executeCommand(REDO_COMMAND);
    assert.equal(graph.connections.length, 3);
    assert.equal(graph.connections.filter((c) => c.from === destination.outputs.b).length, 3);
    assert.deepEqual(connectionIds(graph), [c1.id, c2.id, existing.id].sort());
    assert.equal(source.outputs.b.connectionCount, 0);
    assert.equal(destination.outputs.b.connectionCount, 3);
    assert.ok(graph.connections.includes(existing));
    assert.ok(!existing.destructed);
    cleanup();
  }
  {
    const { viewModel, graph, cleanup } = createHarness();
    const { source, destination, in1, in2 } = addFanoutNodes(graph);
    const c1 = graph.addConnection(source.outputs.b, in1.inputs.input);
    const c2 = graph.addConnection(source.outputs.b, in2.inputs.input);
    viewModel.commandHandler.executeCommand(CLEAR_HISTORY_COMMAND);
    const token = Symbol("veto-second");
    graph.events.checkConnection.subscribe(token, (data, prevent) => {
      if (data.from === destination.outputs.b && data.to === in2.inputs.input) {
        prevent();
      }
    });
    const result = graph.transferOutputConnections(source.outputs.b, destination.outputs.b);
    graph.events.checkConnection.unsubscribe(token);
    assert.equal(result.ok, false);
    assert.equal(typeof result.reason, "string");
    assert.ok(result.reason.length > 0);
    assert.equal(graph.connections.length, 2);
    assert.equal(liveConnection(graph, c1).from, source.outputs.b);
    assert.equal(liveConnection(graph, c2).from, source.outputs.b);
    assert.ok(graph.connections.includes(c1) && graph.connections.includes(c2));
    assert.ok(!c1.destructed && !c2.destructed);
    assert.equal(source.outputs.b.connectionCount, 2);
    assert.equal(destination.outputs.b.connectionCount, 0);
    assert.equal(in1.inputs.input.connectionCount, 1);
    assert.equal(in2.inputs.input.connectionCount, 1);
    assert.equal(viewModel.commandHandler.canExecuteCommand(UNDO_COMMAND), false);
    cleanup();
  }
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
  {
    const { graph, cleanup } = createHarness();
    const { source, destination, in1, in2 } = addFanoutNodes(graph);
    const c1 = graph.addConnection(source.outputs.b, in1.inputs.input);
    const c2 = graph.addConnection(source.outputs.b, in2.inputs.input);
    let checkConnectionCalls = 0;
    let beforeAddCalls = 0;
    let beforeRemoveCalls = 0;
    const removedPayloads = [];
    const addedPayloads = [];
    const assertOriginalGraph = () => {
      assert.equal(graph.connections.length, 2);
      assert.ok(graph.connections.every((c) => c.from === source.outputs.b));
      assert.equal(source.outputs.b.connectionCount, 2);
      assert.equal(destination.outputs.b.connectionCount, 0);
    };
    const assertTransferredGraph = () => {
      assert.equal(graph.connections.length, 2);
      assert.ok(graph.connections.every((c) => c.from === destination.outputs.b));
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
    graph.events.removeConnection.subscribe(tokens[3], (conn) => {
      removedPayloads.push(conn);
      assertTransferredGraph();
    });
    graph.events.addConnection.subscribe(tokens[4], (conn) => {
      addedPayloads.push(conn);
      assertTransferredGraph();
    });
    const result = graph.transferOutputConnections(source.outputs.b, destination.outputs.b);
    tokens.forEach((t, i) => {
      const events = graph.events;
      events[[
        "checkConnection",
        "beforeAddConnection",
        "beforeRemoveConnection",
        "removeConnection",
        "addConnection"
      ][i]].unsubscribe(t);
    });
    assert.equal(result.ok, true);
    assert.equal(result.reason, null);
    assert.equal(checkConnectionCalls, 2);
    assert.equal(beforeAddCalls, 2);
    assert.equal(beforeRemoveCalls, 2);
    assert.equal(removedPayloads.length, 2);
    assert.equal(addedPayloads.length, 2);
    assert.ok(removedPayloads.every((c) => c.from === source.outputs.b));
    assert.deepEqual(removedPayloads.map((c) => c.id).sort(), [c1.id, c2.id].sort());
    assert.deepEqual(addedPayloads.map((c) => c.id).sort(), [c1.id, c2.id].sort());
    assert.ok(addedPayloads.every((c) => c.from === destination.outputs.b));
    assert.ok(addedPayloads.every((c) => graph.connections.includes(c)));
    assert.ok(graph.connections.includes(c1) && graph.connections.includes(c2));
    assert.ok(!c1.destructed && !c2.destructed);
    assertTransferredGraph();
    cleanup();
  }
  {
    const { graph, cleanup } = createHarness();
    const { source, destination, in1 } = addFanoutNodes(graph);
    const c1 = graph.addConnection(source.outputs.b, in1.inputs.input);
    let result = graph.transferOutputConnections(in1.inputs.input, destination.outputs.b);
    assert.equal(result.ok, false);
    assert.equal(typeof result.reason, "string");
    result = graph.transferOutputConnections(source.outputs.b, in1.inputs.input);
    assert.equal(result.ok, false);
    assert.equal(typeof result.reason, "string");
    const otherEditor = new core.Editor();
    const otherNode = otherEditor.graph.addNode(new TestNode());
    result = graph.transferOutputConnections(source.outputs.b, otherNode.outputs.b);
    assert.equal(result.ok, false);
    assert.equal(typeof result.reason, "string");
    const removedNode = graph.addNode(new TestNode());
    const removedOutput = removedNode.outputs.b;
    graph.removeNode(removedNode);
    result = graph.transferOutputConnections(removedOutput, destination.outputs.b);
    assert.equal(result.ok, false);
    assert.equal(typeof result.reason, "string");
    result = graph.transferOutputConnections(source.outputs.b, source.outputs.b);
    assert.deepEqual(result, { ok: true, reason: null });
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
  {
    const { viewModel, editor, graph, handler, cleanup } = createHarness();
    const { source, destination, in1, in2 } = addFanoutNodes(graph);
    const in3 = graph.addNode(new OutputNode());
    const c1 = graph.addConnection(source.outputs.b, in1.inputs.input);
    graph.addConnection(source.outputs.b, in2.inputs.input);
    startShiftDrag(handler, source.outputs.b);
    assert.ok(handler.outputTransfer.value);
    graph.addConnection(source.outputs.b, in3.inputs.input);
    assert.equal(handler.outputTransfer.value, null);
    handler.hoveredOver(destination.outputs.b);
    handler.onMouseUp();
    assert.equal(graph.connections.filter((c) => c.from === destination.outputs.b).length, 0);
    assert.equal(source.outputs.b.connectionCount, 3);
    startShiftDrag(handler, source.outputs.b);
    assert.ok(handler.outputTransfer.value);
    assert.equal(handler.outputTransfer.value.connections.length, 3);
    handler.cancelOutputTransfer();
    assert.equal(handler.outputTransfer.value, null);
    startShiftDrag(handler, source.outputs.b);
    assert.ok(handler.outputTransfer.value);
    graph.removeConnection(c1);
    assert.equal(handler.outputTransfer.value, null);
    handler.hoveredOver(destination.outputs.b);
    handler.onMouseUp();
    assert.equal(graph.connections.filter((c) => c.from === destination.outputs.b).length, 0);
    assert.equal(source.outputs.b.connectionCount, 2);
    startShiftDrag(handler, source.outputs.b);
    assert.ok(handler.outputTransfer.value);
    const template = new core.GraphTemplate({ nodes: [], connections: [] }, editor);
    editor.addGraphTemplate(template);
    viewModel.switchGraph(template);
    assert.notEqual(viewModel.displayedGraph, graph);
    assert.equal(handler.outputTransfer.value, null);
    handler.hoveredOver(destination.outputs.b);
    handler.onMouseUp();
    assert.equal(graph.connections.filter((c) => c.from === destination.outputs.b).length, 0);
    assert.equal(source.outputs.b.connectionCount, 2);
    viewModel.switchGraph(editor.graph);
    assert.equal(viewModel.displayedGraph, graph);
    startShiftDrag(handler, source.outputs.b);
    assert.ok(handler.outputTransfer.value);
    handler.cancelOutputTransfer();
    cleanup();
  }
  {
    const { viewModel, graph, handler, cleanup } = createHarness();
    const { source, destination, in1, in2 } = addFanoutNodes(graph);
    const c1 = graph.addConnection(source.outputs.b, in1.inputs.input);
    viewModel.commandHandler.executeCommand(CLEAR_HISTORY_COMMAND);
    handler.hoveredOver(source.outputs.b);
    handler.onMouseDown({ shiftKey: false });
    assert.equal(handler.outputTransfer.value, null);
    assert.ok(handler.temporaryConnection.value);
    handler.hoveredOver(void 0);
    handler.onMouseUp();
    assert.equal(handler.temporaryConnection.value, null);
    handler.hoveredOver(in2.inputs.input);
    handler.onMouseDown({ shiftKey: true });
    assert.equal(handler.outputTransfer.value, null);
    assert.ok(handler.temporaryConnection.value);
    handler.hoveredOver(void 0);
    handler.onMouseUp();
    assert.equal(handler.temporaryConnection.value, null);
    startShiftDrag(handler, source.outputs.b);
    assert.ok(handler.outputTransfer.value);
    handler.hoveredOver(void 0);
    handler.onMouseUp();
    assert.equal(handler.outputTransfer.value, null);
    startShiftDrag(handler, source.outputs.b);
    assert.ok(handler.outputTransfer.value);
    handler.cancelOutputTransfer();
    assert.equal(handler.outputTransfer.value, null);
    handler.onMouseUp();
    startShiftDrag(handler, source.outputs.b);
    assert.ok(handler.outputTransfer.value);
    handler.onPointerCancel();
    assert.equal(handler.outputTransfer.value, null);
    handler.onMouseUp();
    startShiftDrag(handler, source.outputs.b);
    assert.ok(handler.outputTransfer.value);
    handler.hoveredOver(in2.inputs.input);
    handler.onMouseUp();
    assert.equal(handler.outputTransfer.value, null);
    const token = Symbol("veto-all");
    graph.events.checkConnection.subscribe(token, (data, prevent) => {
      if (data.from === destination.outputs.b) {
        prevent();
      }
    });
    startShiftDrag(handler, source.outputs.b);
    assert.ok(handler.outputTransfer.value);
    handler.hoveredOver(destination.outputs.b);
    assert.equal(handler.outputTransfer.value.status, 2 /* FORBIDDEN */);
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
// Annotate the CommonJS export names for ESM import in node:
0 && (module.exports = {
  run
});
