"use strict";
Object.defineProperty(exports, "__esModule", { value: true });
exports.processElement = processElement;
exports.addFormElementEventHandlers = addFormElementEventHandlers;
exports.isControlledFormElement = isControlledFormElement;
const inferno_shared_1 = require("../../../inferno-shared/index.js");
const inferno_vnode_flags_1 = require("../../../inferno-vnode-flags/index.js");
const InputWrapper_1 = require("./InputWrapper");
const SelectWrapper_1 = require("./SelectWrapper");
const TextareaWrapper_1 = require("./TextareaWrapper");
function processElement(flags, vNode, dom, nextPropsOrEmpty, mounting, isControlled) {
    if ((flags & inferno_vnode_flags_1.VNodeFlags.InputElement) !== 0) {
        (0, InputWrapper_1.applyValueInput)(nextPropsOrEmpty, dom);
    }
    else if ((flags & inferno_vnode_flags_1.VNodeFlags.SelectElement) !== 0) {
        (0, SelectWrapper_1.applyValueSelect)(nextPropsOrEmpty, dom, mounting, vNode);
    }
    else if ((flags & inferno_vnode_flags_1.VNodeFlags.TextareaElement) !== 0) {
        (0, TextareaWrapper_1.applyValueTextArea)(nextPropsOrEmpty, dom, mounting);
    }
    if (isControlled) {
        dom.$V = vNode;
    }
}
function addFormElementEventHandlers(flags, dom, nextPropsOrEmpty) {
    if ((flags & inferno_vnode_flags_1.VNodeFlags.InputElement) !== 0) {
        (0, InputWrapper_1.inputEvents)(dom, nextPropsOrEmpty);
    }
    else if ((flags & inferno_vnode_flags_1.VNodeFlags.SelectElement) !== 0) {
        (0, SelectWrapper_1.selectEvents)(dom);
    }
    else if ((flags & inferno_vnode_flags_1.VNodeFlags.TextareaElement) !== 0) {
        (0, TextareaWrapper_1.textAreaEvents)(dom, nextPropsOrEmpty);
    }
}
function isControlledFormElement(nextPropsOrEmpty) {
    return (0, InputWrapper_1.isCheckedType)(nextPropsOrEmpty.type)
        ? !(0, inferno_shared_1.isNullOrUndef)(nextPropsOrEmpty.checked)
        : !(0, inferno_shared_1.isNullOrUndef)(nextPropsOrEmpty.value);
}
