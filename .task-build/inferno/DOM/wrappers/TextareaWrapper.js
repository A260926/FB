"use strict";
Object.defineProperty(exports, "__esModule", { value: true });
exports.textAreaEvents = textAreaEvents;
exports.applyValueTextArea = applyValueTextArea;
const inferno_shared_1 = require("../../../inferno-shared/index.js");
const wrapper_1 = require("./wrapper");
const attachEvent_1 = require("../events/attachEvent");
const onTextareaInputChange = (0, wrapper_1.createWrappedFunction)('onInput', applyValueTextArea);
const wrappedOnChange = (0, wrapper_1.createWrappedFunction)('onChange');
function textAreaEvents(dom, nextPropsOrEmpty) {
    (0, attachEvent_1.attachEvent)(dom, 'input', onTextareaInputChange);
    if ((0, inferno_shared_1.isFunction)(nextPropsOrEmpty.onChange)) {
        (0, attachEvent_1.attachEvent)(dom, 'change', wrappedOnChange);
    }
}
function applyValueTextArea(nextPropsOrEmpty, dom, mounting) {
    const value = nextPropsOrEmpty.value;
    const domValue = dom.value;
    if ((0, inferno_shared_1.isNullOrUndef)(value)) {
        if (mounting) {
            const defaultValue = nextPropsOrEmpty.defaultValue;
            if (!(0, inferno_shared_1.isNullOrUndef)(defaultValue) && defaultValue !== domValue) {
                dom.defaultValue = defaultValue;
                dom.value = defaultValue;
            }
        }
    }
    else if (domValue !== value) {
        /* There is value so keep it controlled */
        dom.defaultValue = value;
        dom.value = value;
    }
}
