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

// packages/renderer-vue/src/commands/index.ts
var index_exports = {};
__export(index_exports, {
  useCommandHandler: () => useCommandHandler
});
module.exports = __toCommonJS(index_exports);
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
// Annotate the CommonJS export names for ESM import in node:
0 && (module.exports = {
  useCommandHandler
});
