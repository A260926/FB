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

// packages/core/src/index.ts
var index_exports = {};
__export(index_exports, {
  AbstractNode: () => AbstractNode,
  Connection: () => Connection,
  DummyConnection: () => DummyConnection,
  DynamicNode: () => DynamicNode,
  Editor: () => Editor,
  GRAPH_INPUT_NODE_TYPE: () => GRAPH_INPUT_NODE_TYPE,
  GRAPH_NODE_TYPE_PREFIX: () => GRAPH_NODE_TYPE_PREFIX,
  GRAPH_OUTPUT_NODE_TYPE: () => GRAPH_OUTPUT_NODE_TYPE,
  Graph: () => Graph,
  GraphInputNode: () => GraphInputNode,
  GraphOutputNode: () => GraphOutputNode,
  GraphTemplate: () => GraphTemplate,
  Node: () => Node,
  NodeInterface: () => NodeInterface,
  createGraphNodeType: () => createGraphNodeType,
  defineDynamicNode: () => defineDynamicNode,
  defineNode: () => defineNode,
  getGraphNodeTypeString: () => getGraphNodeTypeString
});
module.exports = __toCommonJS(index_exports);

// packages/core/src/connection.ts
var import_uuid = require("uuid");

// packages/events/src/subscribable.ts
var Subscribable = class {
  constructor() {
    this.listenerMap = /* @__PURE__ */ new Map();
    this._listeners = [];
    this.proxyMap = /* @__PURE__ */ new Map();
    this.proxies = [];
  }
  get listeners() {
    return this._listeners.concat(this.proxies.flatMap((getListeners) => getListeners()));
  }
  /**
   * Subscribe to the event / hook
   * @param token A token that can be used to unsubscribe from the event / hook later on
   * @param callback A callback that will be invoked when the event / hook occurs
   */
  subscribe(token, callback) {
    if (this.listenerMap.has(token)) {
      console.warn(
        "Already subscribed. Unsubscribing for you.\nPlease check that you don't accidentally use the same token twice to register two different handlers for the same event/hook."
      );
      this.unsubscribe(token);
    }
    this.listenerMap.set(token, callback);
    this._listeners.push(callback);
  }
  /**
   * Remove a listener
   * @param token The token that was specified when subscribing to the listener.
   * An invalid token does not result in an error.
   */
  unsubscribe(token) {
    if (this.listenerMap.has(token)) {
      const callback = this.listenerMap.get(token);
      this.listenerMap.delete(token);
      const i = this._listeners.indexOf(callback);
      if (i >= 0) {
        this._listeners.splice(i, 1);
      }
    }
  }
  /** This function is only used internally for proxies */
  registerProxy(token, getListeners) {
    if (this.proxyMap.has(token)) {
      console.warn(
        "Already subscribed. Unsubscribing for you.\nPlease check that you don't accidentally use the same token twice to register two different proxies for the same event/hook."
      );
      this.unregisterProxy(token);
    }
    this.proxyMap.set(token, getListeners);
    this.proxies.push(getListeners);
  }
  /** This function is only used internally for proxies */
  unregisterProxy(token) {
    if (!this.proxyMap.has(token)) {
      return;
    }
    const getListeners = this.proxyMap.get(token);
    this.proxyMap.delete(token);
    const i = this.proxies.indexOf(getListeners);
    if (i >= 0) {
      this.proxies.splice(i, 1);
    }
  }
};

// packages/events/src/event.ts
var BaklavaEvent = class extends Subscribable {
  constructor(entity) {
    super();
    this.entity = entity;
  }
  /**
   * Invoke all listeners
   * @param data The data to invoke the listeners with.
   */
  emit(data) {
    this.listeners.forEach((l) => l(data, this.entity));
  }
};
var PreventableBaklavaEvent = class extends Subscribable {
  constructor(entity) {
    super();
    this.entity = entity;
  }
  /**
   * Invoke all listeners.
   * @param data The data to invoke all listeners with
   * @returns An object, where the `prevented` field is `true` when one of the listeners requested to prevent the event, otherwise `false`
   */
  emit(data) {
    let prevented = false;
    const prevent = () => [prevented = true];
    for (const l of Array.from(this.listeners.values())) {
      l(data, prevent, this.entity);
      if (prevented) {
        return { prevented: true };
      }
    }
    return { prevented: false };
  }
};

// packages/events/src/hook.ts
var DynamicSequentialHook = class extends Subscribable {
  execute(data, entity) {
    let currentValue = data;
    for (const callback of this.listeners) {
      currentValue = callback(currentValue, entity);
    }
    return currentValue;
  }
};
var SequentialHook = class extends DynamicSequentialHook {
  constructor(entity) {
    super();
    this.entity = entity;
  }
  execute(data) {
    return super.execute(data, this.entity);
  }
};
var ParallelHook = class extends Subscribable {
  constructor(entity) {
    super();
    this.entity = entity;
  }
  execute(data) {
    const results = [];
    for (const callback of this.listeners) {
      results.push(callback(data, this.entity));
    }
    return results;
  }
};

// packages/events/src/proxy.ts
function createProxy() {
  const token = Symbol();
  const listeners = /* @__PURE__ */ new Map();
  const targets = /* @__PURE__ */ new Set();
  const register = (key, subscribable) => {
    if (subscribable instanceof Subscribable) {
      subscribable.registerProxy(token, () => listeners.get(key)?.listeners ?? []);
    }
  };
  const addSubscribable = (key) => {
    const subscribable = new Subscribable();
    listeners.set(key, subscribable);
    targets.forEach((t) => register(key, t[key]));
  };
  const addTarget = (target) => {
    targets.add(target);
    for (const key of listeners.keys()) {
      register(key, target[key]);
    }
  };
  const removeTarget = (target) => {
    for (const key of listeners.keys()) {
      if (target[key] instanceof Subscribable) {
        target[key].unregisterProxy(token);
      }
    }
    targets.delete(target);
  };
  const destroy = () => {
    targets.forEach((t) => removeTarget(t));
    listeners.clear();
  };
  return new Proxy({}, {
    get(target, key) {
      if (key === "addTarget") {
        return addTarget;
      } else if (key === "removeTarget") {
        return removeTarget;
      } else if (key === "destroy") {
        return destroy;
      }
      if (typeof key !== "string" || key.startsWith("_")) {
        return target[key];
      }
      if (!listeners.has(key)) {
        addSubscribable(key);
      }
      return listeners.get(key);
    }
  });
}

// packages/core/src/connection.ts
var Connection = class {
  constructor(from, to) {
    this.destructed = false;
    this.events = {
      destruct: new BaklavaEvent(this)
    };
    if (!from || !to) {
      throw new Error("Cannot initialize connection with null/undefined for 'from' or 'to' values");
    }
    this.id = (0, import_uuid.v4)();
    this.from = from;
    this.to = to;
    this.from.connectionCount++;
    this.to.connectionCount++;
  }
  destruct() {
    this.events.destruct.emit();
    this.from.connectionCount--;
    this.to.connectionCount--;
    this.destructed = true;
  }
};
var DummyConnection = class {
  constructor(from, to) {
    if (!from || !to) {
      throw new Error("Cannot initialize connection with null/undefined for 'from' or 'to' values");
    }
    this.id = (0, import_uuid.v4)();
    this.from = from;
    this.to = to;
  }
};

// packages/core/src/node.ts
var import_uuid2 = require("uuid");

// packages/core/src/utils.ts
function mapValues(obj, fn) {
  return Object.fromEntries(Object.entries(obj).map(([k, v]) => [k, fn(v)]));
}

// packages/core/src/node.ts
var AbstractNode = class {
  constructor() {
    this._title = "";
    /** Unique identifier of the node */
    this.id = (0, import_uuid2.v4)();
    this.events = {
      loaded: new BaklavaEvent(this),
      beforeAddInput: new PreventableBaklavaEvent(this),
      addInput: new BaklavaEvent(this),
      beforeRemoveInput: new PreventableBaklavaEvent(this),
      removeInput: new BaklavaEvent(this),
      beforeAddOutput: new PreventableBaklavaEvent(this),
      addOutput: new BaklavaEvent(this),
      beforeRemoveOutput: new PreventableBaklavaEvent(this),
      removeOutput: new BaklavaEvent(this),
      beforeTitleChanged: new PreventableBaklavaEvent(this),
      titleChanged: new BaklavaEvent(this),
      update: new BaklavaEvent(this)
    };
    this.hooks = {
      beforeLoad: new SequentialHook(this),
      afterSave: new SequentialHook(this)
    };
  }
  /**
   * The graph instance the node is placed in.
   * `undefined` if the node hasn't been placed in a graph yet.
   */
  get graph() {
    return this.graphInstance;
  }
  /** Customizable display name of the node. */
  get title() {
    return this._title;
  }
  set title(v) {
    if (!this.events.beforeTitleChanged.emit(v).prevented) {
      this._title = v;
      this.events.titleChanged.emit(v);
    }
  }
  /**
   * Add an input interface to the node
   * @param key Key of the input
   * @param input The input instance
   * @returns True when the input was added, otherwise false (prevented by an event handler)
   */
  addInput(key, input) {
    return this.addInterface("input", key, input);
  }
  /**
   * Add an output interface to the node
   * @param key Key of the output
   * @param output The output instance
   * @returns True when the output was added, otherwise false (prevented by an event handler)
   */
  addOutput(key, output) {
    return this.addInterface("output", key, output);
  }
  /**
   * Remove an existing input
   * @param key Key of the input.
   */
  removeInput(key) {
    return this.removeInterface("input", key);
  }
  /**
   * Remove an existing output
   * @param key Key of the output.
   */
  removeOutput(key) {
    return this.removeInterface("output", key);
  }
  /**
   * This function will automatically be called as soon as the node is added to a graph.
   * @param editor Graph instance
   */
  registerGraph(graph) {
    this.graphInstance = graph;
  }
  load(state) {
    this.hooks.beforeLoad.execute(state);
    this.id = state.id;
    this._title = state.title;
    Object.entries(state.inputs).forEach(([k, v]) => {
      if (this.inputs[k]) {
        this.inputs[k].load(v);
        this.inputs[k].nodeId = this.id;
      }
    });
    Object.entries(state.outputs).forEach(([k, v]) => {
      if (this.outputs[k]) {
        this.outputs[k].load(v);
        this.outputs[k].nodeId = this.id;
      }
    });
    this.events.loaded.emit(this);
  }
  save() {
    const inputStates = mapValues(this.inputs, (intf) => intf.save());
    const outputStates = mapValues(this.outputs, (intf) => intf.save());
    const state = {
      type: this.type,
      id: this.id,
      title: this.title,
      inputs: inputStates,
      outputs: outputStates
    };
    return this.hooks.afterSave.execute(state);
  }
  /**
   * @virtual
   * Override this method to execute logic when the node is placed inside a graph
   */
  onPlaced() {
  }
  /**
   * @virtual
   * Override this method to perform cleanup when the node is deleted
   */
  onDestroy() {
  }
  initializeIo() {
    Object.entries(this.inputs).forEach(([key, intf]) => this.initializeIntf("input", key, intf));
    Object.entries(this.outputs).forEach(([key, intf]) => this.initializeIntf("output", key, intf));
  }
  initializeIntf(type, key, intf) {
    intf.isInput = type === "input";
    intf.nodeId = this.id;
    intf.events.setValue.subscribe(this, () => this.events.update.emit({ type, name: key, intf }));
  }
  addInterface(type, key, intf) {
    const beforeEvent = type === "input" ? this.events.beforeAddInput : this.events.beforeAddOutput;
    const afterEvent = type === "input" ? this.events.addInput : this.events.addOutput;
    const ioObject = type === "input" ? this.inputs : this.outputs;
    if (beforeEvent.emit(intf).prevented) {
      return false;
    }
    ioObject[key] = intf;
    this.initializeIntf(type, key, intf);
    afterEvent.emit(intf);
    return true;
  }
  removeInterface(type, key) {
    const beforeEvent = type === "input" ? this.events.beforeRemoveInput : this.events.beforeRemoveOutput;
    const afterEvent = type === "input" ? this.events.removeInput : this.events.removeOutput;
    const io = type === "input" ? this.inputs[key] : this.outputs[key];
    if (!io || beforeEvent.emit(io).prevented) {
      return false;
    }
    if (io.connectionCount > 0) {
      if (this.graphInstance) {
        const connections = this.graphInstance.connections.filter((c) => c.from === io || c.to === io);
        connections.forEach((c) => {
          this.graphInstance.removeConnection(c);
        });
      } else {
        throw new Error(
          "Interface is connected, but no graph instance is specified. Unable to delete interface"
        );
      }
    }
    io.events.setValue.unsubscribe(this);
    if (type === "input") {
      delete this.inputs[key];
    } else {
      delete this.outputs[key];
    }
    afterEvent.emit(io);
    return true;
  }
};
var Node = class extends AbstractNode {
  load(state) {
    super.load(state);
  }
  save() {
    return super.save();
  }
};

// packages/core/src/defineNode.ts
function defineNode(definition) {
  return class extends Node {
    constructor() {
      super();
      this.type = definition.type;
      this.inputs = {};
      this.outputs = {};
      this.calculate = definition.calculate ? (inputs, globalValues) => {
        return definition.calculate.call(this, inputs, globalValues);
      } : void 0;
      this._title = definition.title ?? definition.type;
      this.executeFactory("input", definition.inputs);
      this.executeFactory("output", definition.outputs);
      definition.onCreate?.call(this);
    }
    onPlaced() {
      definition.onPlaced?.call(this);
    }
    onDestroy() {
      definition.onDestroy?.call(this);
    }
    executeFactory(type, factory) {
      Object.keys(factory || {}).forEach((k) => {
        const intf = factory[k]();
        if (type === "input") {
          this.addInput(k, intf);
        } else {
          this.addOutput(k, intf);
        }
      });
    }
  };
}

// packages/core/src/dynamicNode.ts
var DynamicNode = class extends Node {
};
function defineDynamicNode(definition) {
  return class extends DynamicNode {
    constructor() {
      super();
      this.type = definition.type;
      this.inputs = {};
      this.outputs = {};
      this.preventUpdate = false;
      this.staticInputKeys = Object.keys(definition.inputs ?? {});
      this.staticOutputKeys = Object.keys(definition.outputs ?? {});
      this._title = definition.title ?? definition.type;
      this.executeFactory("input", definition.inputs);
      this.executeFactory("output", definition.outputs);
      if (definition.calculate) {
        this.calculate = (inputs, globalValues) => definition.calculate?.call(this, inputs, globalValues);
      }
      definition.onCreate?.call(this);
    }
    onPlaced() {
      this.events.update.subscribe(this, (data) => {
        if (!data) {
          return;
        }
        if (data.type === "input" && this.staticInputKeys.includes(data.name) || data.type === "output" && this.staticOutputKeys.includes(data.name)) {
          this.onUpdate();
        }
      });
      this.onUpdate();
      definition.onPlaced?.call(this);
    }
    onDestroy() {
      definition.onDestroy?.call(this);
    }
    load(state) {
      this.preventUpdate = true;
      this.hooks.beforeLoad.execute(state);
      this.id = state.id;
      this.title = state.title;
      for (const k of this.staticInputKeys) {
        this.inputs[k].load(state.inputs[k]);
        this.inputs[k].nodeId = this.id;
      }
      for (const k of this.staticOutputKeys) {
        this.outputs[k].load(state.outputs[k]);
        this.outputs[k].nodeId = this.id;
      }
      this.preventUpdate = false;
      this.onUpdate();
      this.preventUpdate = true;
      for (const k of Object.keys(state.inputs)) {
        if (!this.staticInputKeys.includes(k)) {
          this.inputs[k].load(state.inputs[k]);
          this.inputs[k].nodeId = this.id;
        }
      }
      for (const k of Object.keys(state.outputs)) {
        if (!this.staticOutputKeys.includes(k)) {
          this.outputs[k].load(state.outputs[k]);
          this.outputs[k].nodeId = this.id;
        }
      }
      this.preventUpdate = false;
      this.events.loaded.emit(this);
    }
    onUpdate() {
      if (this.preventUpdate) {
        return;
      }
      if (this.graph) {
        this.graph.activeTransactions++;
      }
      const inputValues = this.getStaticValues(this.staticInputKeys, this.inputs);
      const outputValues = this.getStaticValues(this.staticOutputKeys, this.outputs);
      const result = definition.onUpdate.call(this, inputValues, outputValues);
      this.updateInterfaces("input", result.inputs ?? {}, result.forceUpdateInputs ?? []);
      this.updateInterfaces("output", result.outputs ?? {}, result.forceUpdateOutputs ?? []);
      if (this.graph) {
        this.graph.activeTransactions--;
      }
    }
    getStaticValues(keys, interfaces) {
      const values = {};
      for (const k of keys) {
        values[k] = interfaces[k].value;
      }
      return values;
    }
    updateInterfaces(type, newInterfaces, forceUpdates) {
      const staticKeys = type === "input" ? this.staticInputKeys : this.staticOutputKeys;
      const currentInterfaces = type === "input" ? this.inputs : this.outputs;
      for (const k of Object.keys(currentInterfaces)) {
        if (staticKeys.includes(k) || newInterfaces[k] && !forceUpdates.includes(k)) {
          continue;
        }
        if (type === "input") {
          this.removeInput(k);
        } else {
          this.removeOutput(k);
        }
      }
      for (const k of Object.keys(newInterfaces)) {
        if (currentInterfaces[k]) {
          continue;
        }
        const intf = newInterfaces[k]();
        if (type === "input") {
          this.addInput(k, intf);
        } else {
          this.addOutput(k, intf);
        }
      }
    }
    executeFactory(type, factory) {
      Object.keys(factory || {}).forEach((k) => {
        const intf = factory[k]();
        if (type === "input") {
          this.addInput(k, intf);
        } else {
          this.addOutput(k, intf);
        }
      });
    }
  };
}

// packages/core/src/graph.ts
var import_uuid5 = require("uuid");

// packages/core/src/graphInterface.ts
var import_uuid4 = require("uuid");

// packages/core/src/nodeInterface.ts
var import_uuid3 = require("uuid");
var NodeInterface = class {
  constructor(name, value) {
    this.id = (0, import_uuid3.v4)();
    /** Id of the node this interface is part of */
    this.nodeId = "";
    /** Whether to show the port (the thing connections connect to) */
    this.port = true;
    /** Whether to hide the node interface in the UI */
    this.hidden = false;
    this.events = {
      setConnectionCount: new BaklavaEvent(this),
      beforeSetValue: new PreventableBaklavaEvent(this),
      setValue: new BaklavaEvent(this),
      updated: new BaklavaEvent(this)
    };
    this.hooks = {
      load: new SequentialHook(this),
      save: new SequentialHook(this)
    };
    this._connectionCount = 0;
    this.name = name;
    this._value = value;
  }
  set connectionCount(v) {
    this._connectionCount = v;
    this.events.setConnectionCount.emit(v);
  }
  get connectionCount() {
    return this._connectionCount;
  }
  set value(v) {
    if (this.events.beforeSetValue.emit(v).prevented) {
      return;
    }
    this._value = v;
    this.events.setValue.emit(v);
  }
  get value() {
    return this._value;
  }
  load(state) {
    this.id = state.id;
    this.templateId = state.templateId;
    this.value = state.value;
    this.hooks.load.execute(state);
  }
  save() {
    const state = {
      id: this.id,
      templateId: this.templateId,
      value: this.value
    };
    return this.hooks.save.execute(state);
  }
  setComponent(value) {
    this.component = value;
    return this;
  }
  setPort(value) {
    this.port = value;
    return this;
  }
  setHidden(value) {
    this.hidden = value;
    return this;
  }
  use(middleware, ...args) {
    middleware(this, ...args);
    return this;
  }
};

// packages/core/src/graphInterface.ts
var GRAPH_INPUT_NODE_TYPE = "__baklava_SubgraphInputNode";
var GRAPH_OUTPUT_NODE_TYPE = "__baklava_SubgraphOutputNode";
var GraphInterfaceNode = class extends Node {
  constructor() {
    super();
    this.graphInterfaceId = (0, import_uuid4.v4)();
  }
  onPlaced() {
    super.onPlaced();
    this.initializeIo();
  }
  save() {
    return {
      ...super.save(),
      graphInterfaceId: this.graphInterfaceId
    };
  }
  load(state) {
    super.load(state);
    this.graphInterfaceId = state.graphInterfaceId;
  }
};
var GraphInputNode = class extends GraphInterfaceNode {
  constructor() {
    super(...arguments);
    this.type = GRAPH_INPUT_NODE_TYPE;
    this.inputs = {
      name: new NodeInterface("Name", "Input")
    };
    this.outputs = {
      placeholder: new NodeInterface("Value", void 0)
    };
  }
  static isGraphInputNode(v) {
    return v.type === GRAPH_INPUT_NODE_TYPE;
  }
};
var GraphOutputNode = class extends GraphInterfaceNode {
  constructor() {
    super(...arguments);
    this.type = GRAPH_OUTPUT_NODE_TYPE;
    this.inputs = {
      name: new NodeInterface("Name", "Output"),
      placeholder: new NodeInterface("Value", void 0)
    };
    this.outputs = {
      output: new NodeInterface("Output", void 0).setHidden(true)
    };
    this.calculate = ({ placeholder }) => ({
      output: placeholder
    });
  }
  static isGraphOutputNode(v) {
    return v.type === GRAPH_OUTPUT_NODE_TYPE;
  }
};

// packages/core/src/graph.ts
var Graph = class {
  constructor(editor, template) {
    this.id = (0, import_uuid5.v4)();
    this.activeTransactions = 0;
    this._nodes = [];
    this._connections = [];
    this._loading = false;
    this._destroying = false;
    this.events = {
      beforeAddNode: new PreventableBaklavaEvent(this),
      addNode: new BaklavaEvent(this),
      beforeRemoveNode: new PreventableBaklavaEvent(this),
      removeNode: new BaklavaEvent(this),
      beforeAddConnection: new PreventableBaklavaEvent(this),
      addConnection: new BaklavaEvent(this),
      checkConnection: new PreventableBaklavaEvent(this),
      beforeRemoveConnection: new PreventableBaklavaEvent(this),
      removeConnection: new BaklavaEvent(this)
    };
    this.hooks = {
      save: new SequentialHook(this),
      load: new SequentialHook(this),
      checkConnection: new ParallelHook(this)
    };
    this.nodeEvents = createProxy();
    this.nodeHooks = createProxy();
    this.connectionEvents = createProxy();
    this.editor = editor;
    this.template = template;
    editor.registerGraph(this);
  }
  /** List of all nodes in this graph */
  get nodes() {
    return this._nodes;
  }
  /** List of all connections in this graph */
  get connections() {
    return this._connections;
  }
  /** Whether the graph is currently in the process of loading a saved graph */
  get loading() {
    return this._loading;
  }
  /** Whether the graph is currently in the process of destroying itself */
  get destroying() {
    return this._destroying;
  }
  get inputs() {
    const inputNodes = this.nodes.filter((n) => n.type === GRAPH_INPUT_NODE_TYPE);
    return inputNodes.map((n) => ({
      id: n.graphInterfaceId,
      name: n.inputs.name.value,
      nodeId: n.id,
      nodeInterfaceId: n.outputs.placeholder.id
    }));
  }
  get outputs() {
    const outputNodes = this.nodes.filter((n) => n.type === GRAPH_OUTPUT_NODE_TYPE);
    return outputNodes.map((n) => ({
      id: n.graphInterfaceId,
      name: n.inputs.name.value,
      nodeId: n.id,
      nodeInterfaceId: n.outputs.output.id
    }));
  }
  /**
   * Add a node to the list of nodes.
   * @param node Instance of a node
   * @returns Instance of the node or undefined if the node was not added
   */
  addNode(node) {
    if (this.events.beforeAddNode.emit(node).prevented) {
      return;
    }
    this.nodeEvents.addTarget(node.events);
    this.nodeHooks.addTarget(node.hooks);
    node.registerGraph(this);
    this._nodes.push(node);
    node = this.nodes.find((n) => n.id === node.id);
    node.onPlaced();
    this.events.addNode.emit(node);
    return node;
  }
  /**
   * Removes a node from the list.
   * Will also remove all connections from and to the node.
   * @param node Reference to a node in the list.
   */
  removeNode(node) {
    if (this.nodes.includes(node)) {
      if (this.events.beforeRemoveNode.emit(node).prevented) {
        return;
      }
      const interfaces = [...Object.values(node.inputs), ...Object.values(node.outputs)];
      this.connections.filter((c) => interfaces.includes(c.from) || interfaces.includes(c.to)).forEach((c) => this.removeConnection(c));
      this._nodes.splice(this.nodes.indexOf(node), 1);
      this.events.removeNode.emit(node);
      node.onDestroy();
      this.nodeEvents.removeTarget(node.events);
      this.nodeHooks.removeTarget(node.hooks);
    }
  }
  /**
   * Add a connection to the list of connections.
   * @param from Start interface for the connection
   * @param to Target interface for the connection
   * @returns The created connection. If no connection could be created, returns `undefined`.
   */
  addConnection(from, to) {
    const checkConnectionResult = this.checkConnection(from, to);
    if (!checkConnectionResult.connectionAllowed) {
      return void 0;
    }
    if (this.events.beforeAddConnection.emit({ from, to }).prevented) {
      return;
    }
    for (const connectionToRemove of checkConnectionResult.connectionsInDanger) {
      const instance = this.connections.find((c2) => c2.id === connectionToRemove.id);
      if (instance) {
        this.removeConnection(instance);
      }
    }
    const c = new Connection(checkConnectionResult.dummyConnection.from, checkConnectionResult.dummyConnection.to);
    this.internalAddConnection(c);
    return c;
  }
  /**
   * Remove a connection from the list of connections.
   * @param connection Connection instance that should be removed.
   */
  removeConnection(connection) {
    if (this.connections.includes(connection)) {
      if (this.events.beforeRemoveConnection.emit(connection).prevented) {
        return;
      }
      connection.destruct();
      this._connections.splice(this.connections.indexOf(connection), 1);
      this.events.removeConnection.emit(connection);
      this.connectionEvents.removeTarget(connection.events);
    }
  }
  /**
   * Transfer all connections that currently start at the `source` output interface
   * to the `destination` output interface.
   *
   * The transfer is atomic: either all connections are moved or the graph is left unchanged.
   * Connections that already exist at the destination interface are kept, and every
   * transferred connection keeps its `Connection` instance, its id and its target interface.
   *
   * Both interfaces must be output interfaces of nodes that are part of this graph.
   * Transferring to the same interface or transferring from an interface without
   * connections is a no-op and reports success.
   *
   * @param source Output interface whose connections should be moved
   * @param destination Output interface that should receive the connections
   * @returns An object with `ok` indicating success and `reason` being `null` on success
   * or a human-readable reason when the transfer was rejected.
   */
  transferOutputConnections(source, destination) {
    const fail = (reason) => ({ ok: false, reason });
    if (!source || source.isInput !== false) {
      return fail("Source interface is not an output interface");
    }
    if (!destination || destination.isInput !== false) {
      return fail("Destination interface is not an output interface");
    }
    const sourceNode = this.findNodeById(source.nodeId);
    if (!sourceNode || !Object.values(sourceNode.outputs).includes(source)) {
      return fail("Source interface does not belong to a node in this graph");
    }
    const destinationNode = this.findNodeById(destination.nodeId);
    if (!destinationNode || !Object.values(destinationNode.outputs).includes(destination)) {
      return fail("Destination interface does not belong to a node in this graph");
    }
    if (source === destination) {
      return { ok: true, reason: null };
    }
    const transferredConnections = this.connections.filter((c) => c.from === source);
    if (transferredConnections.length === 0) {
      return { ok: true, reason: null };
    }
    for (const connection of transferredConnections) {
      const to = connection.to;
      if (destination.nodeId === to.nodeId) {
        return fail("Transferring the connections would create a connection from a node to itself");
      }
      if (this.connections.some((c) => c.from === destination && c.to === to)) {
        return fail("A connection from the destination output to the same input already exists");
      }
      const checkConnectionResult = this.checkConnection(destination, to);
      if (!checkConnectionResult.connectionAllowed) {
        return fail("The connection check rejected transferring a connection to the destination output");
      }
      const foreignConnectionInDanger = checkConnectionResult.connectionsInDanger.some(
        (c) => !transferredConnections.some((t) => t.id === c.id)
      );
      if (foreignConnectionInDanger) {
        return fail(
          "Transferring the connections would require removing connections outside of the transferred bundle"
        );
      }
      if (this.events.beforeAddConnection.emit({ from: destination, to }).prevented) {
        return fail("Adding a connection from the destination output was prevented");
      }
      if (this.events.beforeRemoveConnection.emit(connection).prevented) {
        return fail("Removing a connection from the source output was prevented");
      }
    }
    for (const connection of transferredConnections) {
      connection.from = destination;
    }
    source.connectionCount -= transferredConnections.length;
    destination.connectionCount += transferredConnections.length;
    for (const connection of transferredConnections) {
      this.events.removeConnection.emit({ id: connection.id, from: source, to: connection.to });
      this.events.addConnection.emit(connection);
    }
    return { ok: true, reason: null };
  }
  /**
   * Checks, whether a connection between two node interfaces would be valid.
   * @param from The starting node interface (must be an output interface)
   * @param to The target node interface (must be an input interface)
   * @returns Whether the connection is allowed or not.
   */
  checkConnection(from, to) {
    if (!from || !to) {
      return { connectionAllowed: false };
    }
    const fromNode = this.findNodeById(from.nodeId);
    const toNode = this.findNodeById(to.nodeId);
    if (fromNode && toNode && fromNode === toNode) {
      return { connectionAllowed: false };
    }
    if (from.isInput && !to.isInput) {
      const tmp = from;
      from = to;
      to = tmp;
    }
    if (from.isInput || !to.isInput) {
      return { connectionAllowed: false };
    }
    if (this.connections.some((c) => c.from === from && c.to === to)) {
      return { connectionAllowed: false };
    }
    if (this.events.checkConnection.emit({ from, to }).prevented) {
      return { connectionAllowed: false };
    }
    const hookResults = this.hooks.checkConnection.execute({ from, to });
    if (hookResults.some((hr) => !hr.connectionAllowed)) {
      return { connectionAllowed: false };
    }
    const connectionsInDanger = Array.from(new Set(hookResults.flatMap((hr) => hr.connectionsInDanger)));
    return {
      connectionAllowed: true,
      dummyConnection: new DummyConnection(from, to),
      connectionsInDanger
    };
  }
  /**
   * Finds the NodeInterface with the provided id, as long as it exists in this graph
   * @param id id of the NodeInterface to find
   * @returns The NodeInterface if found, otherwise undefined
   */
  findNodeInterface(id) {
    for (const node of this.nodes) {
      for (const k in node.inputs) {
        const nodeInput = node.inputs[k];
        if (nodeInput.id === id) {
          return nodeInput;
        }
      }
      for (const k in node.outputs) {
        const nodeOutput = node.outputs[k];
        if (nodeOutput.id === id) {
          return nodeOutput;
        }
      }
    }
  }
  /**
   * Finds the Node with the provided id, as long as it exists in this graph
   * @param id id of the Node to find
   * @returns The Node if found, otherwise undefined
   */
  findNodeById(id) {
    return this.nodes.find((n) => n.id === id);
  }
  /**
   * Load a state
   * @param state State to load
   * @returns An array of warnings that occured during loading. If the array is empty, the state was successfully loaded.
   */
  load(state) {
    try {
      this._loading = true;
      const warnings = [];
      for (let i = this.connections.length - 1; i >= 0; i--) {
        this.removeConnection(this.connections[i]);
      }
      for (let i = this.nodes.length - 1; i >= 0; i--) {
        this.removeNode(this.nodes[i]);
      }
      this.id = state.id;
      for (const n of state.nodes) {
        const nodeInformation = this.editor.nodeTypes.get(n.type);
        if (!nodeInformation) {
          warnings.push(`Node type ${n.type} is not registered`);
          continue;
        }
        const node = new nodeInformation.type();
        this.addNode(node);
        node.load(n);
      }
      for (const c of state.connections) {
        const fromIf = this.findNodeInterface(c.from);
        const toIf = this.findNodeInterface(c.to);
        if (!fromIf) {
          warnings.push(`Could not find interface with id ${c.from}`);
          continue;
        } else if (!toIf) {
          warnings.push(`Could not find interface with id ${c.to}`);
          continue;
        } else {
          const conn = new Connection(fromIf, toIf);
          conn.id = c.id;
          this.internalAddConnection(conn);
        }
      }
      this.hooks.load.execute(state);
      return warnings;
    } finally {
      this._loading = false;
    }
  }
  /**
   * Save a state
   * @returns Current state
   */
  save() {
    const state = {
      id: this.id,
      nodes: this.nodes.map((n) => n.save()),
      connections: this.connections.map((c) => ({
        id: c.id,
        from: c.from.id,
        to: c.to.id
      })),
      inputs: this.inputs,
      outputs: this.outputs
    };
    return this.hooks.save.execute(state);
  }
  destroy() {
    this._destroying = true;
    for (const n of this.nodes) {
      this.removeNode(n);
    }
    this.editor.unregisterGraph(this);
  }
  internalAddConnection(c) {
    this.connectionEvents.addTarget(c.events);
    this._connections.push(c);
    this.events.addConnection.emit(c);
  }
};

// packages/core/src/graphNode.ts
var GRAPH_NODE_TYPE_PREFIX = "__baklava_GraphNode-";
function getGraphNodeTypeString(template) {
  return GRAPH_NODE_TYPE_PREFIX + template.id;
}
var PROXY_INTERFACE_SKIP_PROPERTIES = [
  "component",
  "connectionCount",
  "events",
  "hidden",
  "hooks",
  "id",
  "isInput",
  "name",
  "nodeId",
  "port",
  "templateId",
  "value"
];
function createGraphNodeType(template) {
  return class GraphNode extends AbstractNode {
    constructor() {
      super(...arguments);
      this.type = getGraphNodeTypeString(template);
      this.inputs = {};
      this.outputs = {};
      this.template = template;
      this.calculate = async (inputs, context) => {
        if (!this.subgraph) {
          throw new Error(`GraphNode ${this.id}: calculate called without subgraph being initialized`);
        }
        if (!context.engine || typeof context.engine !== "object") {
          throw new Error(`GraphNode ${this.id}: calculate called but no engine provided in context`);
        }
        const graphInputs = context.engine.getInputValues(this.subgraph);
        for (const input of this.subgraph.inputs) {
          graphInputs.set(input.nodeInterfaceId, inputs[input.id]);
        }
        const result = await context.engine.runGraph(
          this.subgraph,
          graphInputs,
          context.globalValues
        );
        const outputs = {};
        for (const output of this.subgraph.outputs) {
          outputs[output.id] = result.get(output.nodeId)?.get("output");
        }
        outputs._calculationResults = result;
        return outputs;
      };
    }
    get title() {
      return this._title;
    }
    set title(v) {
      this.template.name = v;
    }
    load(state) {
      if (!this.subgraph) {
        throw new Error("Cannot load a graph node without a graph");
      }
      if (!this.template) {
        throw new Error("Unable to load graph node without graph template");
      }
      this.subgraph.load(state.graphState);
      super.load(state);
    }
    save() {
      if (!this.subgraph) {
        throw new Error("Cannot save a graph node without a graph");
      }
      const state = super.save();
      return {
        ...state,
        graphState: this.subgraph.save()
      };
    }
    onPlaced() {
      this.template.events.updated.subscribe(this, () => this.initialize());
      this.template.events.nameChanged.subscribe(this, (name) => {
        this._title = name;
      });
      this.initialize();
    }
    onDestroy() {
      this.template.events.updated.unsubscribe(this);
      this.template.events.nameChanged.unsubscribe(this);
      this.subgraph?.destroy();
    }
    initialize() {
      if (this.subgraph) {
        this.subgraph.destroy();
      }
      this.subgraph = this.template.createGraph();
      this._title = this.template.name;
      this.updateInterfaces();
      this.events.update.emit(null);
    }
    updateInterfaces() {
      if (!this.subgraph) {
        throw new Error("Trying to update interfaces without graph instance");
      }
      for (const graphInput of this.subgraph.inputs) {
        if (!(graphInput.id in this.inputs)) {
          this.addInput(graphInput.id, this.createProxyInterface(graphInput, true));
        } else {
          this.inputs[graphInput.id].name = graphInput.name;
        }
      }
      for (const k of Object.keys(this.inputs)) {
        if (!this.subgraph.inputs.some((gi) => gi.id === k)) {
          this.removeInput(k);
        }
      }
      for (const graphOutput of this.subgraph.outputs) {
        if (!(graphOutput.id in this.outputs)) {
          this.addOutput(graphOutput.id, this.createProxyInterface(graphOutput, false));
        } else {
          this.outputs[graphOutput.id].name = graphOutput.name;
        }
      }
      for (const k of Object.keys(this.outputs)) {
        if (!this.subgraph.outputs.some((gi) => gi.id === k)) {
          this.removeOutput(k);
        }
      }
      this.addOutput("_calculationResults", new NodeInterface("_calculationResults", void 0).setHidden(true));
    }
    /**
     * When we create a interface in the graph node, we hide certain properties of the interface in the subgraph.
     * For example, the `type` property or the `allowMultipleConnections` property.
     * These properties should be proxied to the subgraph interface, so they behave the same as the original interface.
     */
    createProxyInterface(graphInterface, isInput) {
      const newInterface = new NodeInterface(graphInterface.name, void 0);
      return new Proxy(newInterface, {
        get: (target, prop) => {
          if (PROXY_INTERFACE_SKIP_PROPERTIES.includes(prop) || prop in target || typeof prop === "string" && prop.startsWith("__v_")) {
            return Reflect.get(target, prop);
          }
          let placeholderIntfId;
          if (isInput) {
            const subgraphInterfaceNode = this.subgraph?.nodes.find(
              (n) => GraphInputNode.isGraphInputNode(n) && n.graphInterfaceId === graphInterface.id
            );
            placeholderIntfId = subgraphInterfaceNode?.outputs.placeholder.id;
          } else {
            const subgraphInterfaceNode = this.subgraph?.nodes.find(
              (n) => GraphOutputNode.isGraphOutputNode(n) && n.graphInterfaceId === graphInterface.id
            );
            placeholderIntfId = subgraphInterfaceNode?.inputs.placeholder.id;
          }
          const conn = this.subgraph?.connections.find(
            (c) => placeholderIntfId === (isInput ? c.from : c.to)?.id
          );
          const intf = isInput ? conn?.to : conn?.from;
          if (intf) {
            return Reflect.get(intf, prop);
          }
          return void 0;
        }
      });
    }
  };
}

// packages/core/src/graphTemplate.ts
var import_uuid6 = require("uuid");
var GraphTemplate = class _GraphTemplate {
  constructor(state, editor) {
    /** Graph template id */
    this.id = (0, import_uuid6.v4)();
    this._name = "Subgraph";
    this.events = {
      nameChanged: new BaklavaEvent(this),
      updated: new BaklavaEvent(this)
    };
    this.hooks = {
      beforeLoad: new SequentialHook(this),
      afterSave: new SequentialHook(this)
    };
    this.editor = editor;
    if (state.id) {
      this.id = state.id;
    }
    if (state.name) {
      this._name = state.name;
    }
    this.update(state);
  }
  /** Create a new GraphTemplate from the nodes and connections inside the graph instance */
  static fromGraph(graph, editor) {
    return new _GraphTemplate(graph.save(), editor);
  }
  /** Get the name of the graph template */
  get name() {
    return this._name;
  }
  /** Set the name of the graph template */
  set name(v) {
    this._name = v;
    this.events.nameChanged.emit(v);
    const nt = this.editor.nodeTypes.get(getGraphNodeTypeString(this));
    if (nt) {
      nt.title = v;
    }
  }
  /** List of all inputs to the graph template */
  get inputs() {
    const inputNodes = this.nodes.filter((n) => n.type === GRAPH_INPUT_NODE_TYPE);
    return inputNodes.map((n) => ({
      id: n.graphInterfaceId,
      name: n.inputs.name.value,
      nodeId: n.id,
      nodeInterfaceId: n.outputs.placeholder.id
    }));
  }
  /** List of all outputs of the graph template */
  get outputs() {
    const outputNodes = this.nodes.filter((n) => n.type === GRAPH_OUTPUT_NODE_TYPE);
    return outputNodes.map((n) => ({
      id: n.graphInterfaceId,
      name: n.inputs.name.value,
      nodeId: n.id,
      nodeInterfaceId: n.outputs.output.id
    }));
  }
  /** Update the state of the graph template with the provided state */
  update(state) {
    this.nodes = state.nodes;
    this.connections = state.connections;
    this.events.updated.emit();
  }
  save() {
    return {
      id: this.id,
      name: this.name,
      nodes: this.nodes,
      connections: this.connections,
      inputs: this.inputs,
      outputs: this.outputs
    };
  }
  /**
   * Create a new graph instance from this template
   * or load the state into the provided graph instance.
   */
  createGraph(graph) {
    const idMap = /* @__PURE__ */ new Map();
    const createNewId = (oldId) => {
      const newId = (0, import_uuid6.v4)();
      idMap.set(oldId, newId);
      return newId;
    };
    const getNewId = (oldId) => {
      const newId = idMap.get(oldId);
      if (!newId) {
        throw new Error(`Unable to create graph from template: Could not map old id ${oldId} to new id`);
      }
      return newId;
    };
    const mapNodeInterfaceIds = (interfaceStates) => {
      return mapValues(interfaceStates, (intf) => {
        const clonedIntf = {
          id: createNewId(intf.id),
          templateId: intf.id,
          value: intf.value
        };
        return clonedIntf;
      });
    };
    const nodes = this.nodes.map((n) => ({
      ...n,
      id: createNewId(n.id),
      inputs: mapNodeInterfaceIds(n.inputs),
      outputs: mapNodeInterfaceIds(n.outputs)
    }));
    const connections = this.connections.map((c) => ({
      id: createNewId(c.id),
      from: getNewId(c.from),
      to: getNewId(c.to)
    }));
    const inputs = this.inputs.map((i) => ({
      id: i.id,
      name: i.name,
      nodeId: getNewId(i.nodeId),
      nodeInterfaceId: getNewId(i.nodeInterfaceId)
    }));
    const outputs = this.outputs.map((o) => ({
      id: o.id,
      name: o.name,
      nodeId: getNewId(o.nodeId),
      nodeInterfaceId: getNewId(o.nodeInterfaceId)
    }));
    const clonedState = {
      id: (0, import_uuid6.v4)(),
      nodes,
      connections,
      inputs,
      outputs
    };
    if (!graph) {
      graph = new Graph(this.editor);
    }
    const warnings = graph.load(clonedState);
    warnings.forEach((w) => console.warn(w));
    graph.template = this;
    return graph;
  }
};

// packages/core/src/editor.ts
var Editor = class {
  constructor() {
    this.events = {
      loaded: new BaklavaEvent(this),
      beforeRegisterNodeType: new PreventableBaklavaEvent(this),
      registerNodeType: new BaklavaEvent(this),
      beforeUnregisterNodeType: new PreventableBaklavaEvent(this),
      unregisterNodeType: new BaklavaEvent(this),
      beforeAddGraphTemplate: new PreventableBaklavaEvent(this),
      addGraphTemplate: new BaklavaEvent(this),
      beforeRemoveGraphTemplate: new PreventableBaklavaEvent(this),
      removeGraphTemplate: new BaklavaEvent(this),
      registerGraph: new BaklavaEvent(this),
      unregisterGraph: new BaklavaEvent(this)
    };
    this.hooks = {
      save: new SequentialHook(this),
      load: new SequentialHook(this)
    };
    this.graphTemplateEvents = createProxy();
    this.graphTemplateHooks = createProxy();
    this.graphEvents = createProxy();
    this.graphHooks = createProxy();
    this.nodeEvents = createProxy();
    this.nodeHooks = createProxy();
    this.connectionEvents = createProxy();
    this._graphs = /* @__PURE__ */ new Set();
    this._nodeTypes = /* @__PURE__ */ new Map();
    this._graph = new Graph(this);
    this._graphTemplates = [];
    this._loading = false;
    this.registerNodeType(GraphInputNode);
    this.registerNodeType(GraphOutputNode);
  }
  /** List of all registered node types */
  get nodeTypes() {
    return this._nodeTypes;
  }
  /** The root graph */
  get graph() {
    return this._graph;
  }
  /** List of all registered graph templates (subgraphs) */
  get graphTemplates() {
    return this._graphTemplates;
  }
  /** Set of all graphs in the editor, including subgraphs */
  get graphs() {
    return this._graphs;
  }
  /** Whether the editor is currently in the process of loading a saved graph */
  get loading() {
    return this._loading;
  }
  /**
   * Register a new node type
   * @param type Actual type / constructor of the node
   * @param options Optionally specify a title and/or a category for this node
   */
  registerNodeType(type, options) {
    if (this.events.beforeRegisterNodeType.emit({ type, options }).prevented) {
      return;
    }
    const nodeInstance = new type();
    this._nodeTypes.set(nodeInstance.type, {
      type,
      category: options?.category ?? "default",
      title: options?.title ?? nodeInstance.title
    });
    this.events.registerNodeType.emit({ type, options });
  }
  /**
   * Unregister an existing node type. Will also remove all the nodes of this type in all graphs.
   * @param type String type or node constructor, from which the type will be detected
   */
  unregisterNodeType(type) {
    const stringType = typeof type === "string" ? type : new type().type;
    if (this.nodeTypes.has(stringType)) {
      if (this.events.beforeUnregisterNodeType.emit(stringType).prevented) {
        return;
      }
      this._nodeTypes.delete(stringType);
      this.events.unregisterNodeType.emit(stringType);
    }
  }
  addGraphTemplate(template) {
    if (this.events.beforeAddGraphTemplate.emit(template).prevented) {
      return;
    }
    this._graphTemplates.push(template);
    this.graphTemplateEvents.addTarget(template.events);
    this.graphTemplateHooks.addTarget(template.hooks);
    const nt = createGraphNodeType(template);
    this.registerNodeType(nt, { category: "Subgraphs", title: template.name });
    this.events.addGraphTemplate.emit(template);
  }
  removeGraphTemplate(template) {
    if (this.graphTemplates.includes(template)) {
      if (this.events.beforeRemoveGraphTemplate.emit(template).prevented) {
        return;
      }
      const graphNodeType = getGraphNodeTypeString(template);
      for (const g of [this.graph, ...this.graphs.values()]) {
        const nodesToRemove = g.nodes.filter((n) => n.type === graphNodeType);
        for (const n of nodesToRemove) {
          g.removeNode(n);
        }
      }
      this.unregisterNodeType(graphNodeType);
      this._graphTemplates.splice(this._graphTemplates.indexOf(template), 1);
      this.graphTemplateEvents.removeTarget(template.events);
      this.graphTemplateHooks.removeTarget(template.hooks);
      this.events.removeGraphTemplate.emit(template);
    }
  }
  registerGraph(graph) {
    this.graphEvents.addTarget(graph.events);
    this.graphHooks.addTarget(graph.hooks);
    this.nodeEvents.addTarget(graph.nodeEvents);
    this.nodeHooks.addTarget(graph.nodeHooks);
    this.connectionEvents.addTarget(graph.connectionEvents);
    this.events.registerGraph.emit(graph);
    this._graphs.add(graph);
  }
  unregisterGraph(graph) {
    this.graphEvents.removeTarget(graph.events);
    this.graphHooks.removeTarget(graph.hooks);
    this.nodeEvents.removeTarget(graph.nodeEvents);
    this.nodeHooks.removeTarget(graph.nodeHooks);
    this.connectionEvents.removeTarget(graph.connectionEvents);
    this.events.unregisterGraph.emit(graph);
    this._graphs.delete(graph);
  }
  /**
   * Load a state
   * @param state State to load
   * @returns An array of warnings that occured during loading. If the array is empty, the state was successfully loaded.
   */
  load(state) {
    try {
      this._loading = true;
      state = this.hooks.load.execute(state);
      while (this.graphTemplates.length > 0) {
        this.removeGraphTemplate(this.graphTemplates[0]);
      }
      state.graphTemplates.forEach((tState) => {
        const template = new GraphTemplate(tState, this);
        this.addGraphTemplate(template);
      });
      const warnings = this._graph.load(state.graph);
      this.events.loaded.emit();
      warnings.forEach((w) => console.warn(w));
      return warnings;
    } finally {
      this._loading = false;
    }
  }
  /**
   * Save a state
   * @returns Current state
   */
  save() {
    const state = {
      graph: this.graph.save(),
      graphTemplates: this.graphTemplates.map((t) => t.save())
    };
    return this.hooks.save.execute(state);
  }
};
// Annotate the CommonJS export names for ESM import in node:
0 && (module.exports = {
  AbstractNode,
  Connection,
  DummyConnection,
  DynamicNode,
  Editor,
  GRAPH_INPUT_NODE_TYPE,
  GRAPH_NODE_TYPE_PREFIX,
  GRAPH_OUTPUT_NODE_TYPE,
  Graph,
  GraphInputNode,
  GraphOutputNode,
  GraphTemplate,
  Node,
  NodeInterface,
  createGraphNodeType,
  defineDynamicNode,
  defineNode,
  getGraphNodeTypeString
});
