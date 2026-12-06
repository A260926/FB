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

// packages/core/test/OutputNode.ts
var OutputNode_exports = {};
__export(OutputNode_exports, {
  default: () => OutputNode_default
});
module.exports = __toCommonJS(OutputNode_exports);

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

// packages/core/src/graphTemplate.ts
var import_uuid6 = require("uuid");

// packages/core/test/OutputNode.ts
var OutputNode_default = defineNode({
  type: "OutputNode",
  inputs: {
    input: () => new NodeInterface("test", 3)
  }
});
