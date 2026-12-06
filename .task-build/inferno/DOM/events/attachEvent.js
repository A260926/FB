"use strict";
Object.defineProperty(exports, "__esModule", { value: true });
exports.attachEvent = attachEvent;
const inferno_shared_1 = require("../../../inferno-shared/index.js");
function attachEvent(dom, eventName, handler) {
    const previousKey = `$${eventName}`;
    const previousArgs = dom[previousKey];
    if (previousArgs) {
        if (previousArgs[1].wrapped) {
            return;
        }
        dom.removeEventListener(previousArgs[0], previousArgs[1]);
        dom[previousKey] = null;
    }
    if ((0, inferno_shared_1.isFunction)(handler)) {
        dom.addEventListener(eventName, handler);
        dom[previousKey] = [eventName, handler];
    }
}
