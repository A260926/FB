"use strict";
Object.defineProperty(exports, "__esModule", { value: true });
exports.createWrappedFunction = createWrappedFunction;
const inferno_shared_1 = require("../../../inferno-shared/index.js");
const common_1 = require("../utils/common");
function triggerEventListener(props, methodName, e) {
    const listener = props[methodName];
    if (listener) {
        if (listener.event) {
            listener.event(listener.data, e);
        }
        else {
            listener(e);
        }
    }
    else {
        const nativeListenerName = methodName.toLowerCase();
        if ((0, inferno_shared_1.isFunction)(props[nativeListenerName])) {
            props[nativeListenerName](e);
        }
    }
}
function createWrappedFunction(methodName, applyValue) {
    const fnWrapper = function fnWrapper(e) {
        const vNode = this.$V;
        // If vNode is gone by the time event fires, no-op
        if ((0, inferno_shared_1.isNullOrUndef)(vNode)) {
            return;
        }
        const props = vNode.props ?? common_1.EMPTY_OBJ;
        const dom = vNode.dom;
        if ((0, inferno_shared_1.isString)(methodName)) {
            triggerEventListener(props, methodName, e);
        }
        else {
            for (let i = 0, len = methodName.length; i < len; ++i) {
                const name = methodName[i];
                triggerEventListener(props, name, e);
            }
        }
        if ((0, inferno_shared_1.isFunction)(applyValue)) {
            const newVNode = this.$V;
            const newProps = newVNode.props ?? common_1.EMPTY_OBJ;
            applyValue(newProps, dom, false, newVNode);
        }
    };
    Object.defineProperty(fnWrapper, 'wrapped', {
        configurable: false,
        enumerable: false,
        value: true,
        writable: false,
    });
    return fnWrapper;
}
