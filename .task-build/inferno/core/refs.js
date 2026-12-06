"use strict";
Object.defineProperty(exports, "__esModule", { value: true });
exports.createRef = createRef;
exports.forwardRef = forwardRef;
exports.unmountRef = unmountRef;
exports.mountRef = mountRef;
const inferno_shared_1 = require("../../inferno-shared/index.js");
const common_1 = require("../DOM/utils/common");
function createRef() {
    return {
        current: null,
    };
}
// TODO: Make this return value typed
function forwardRef(render) {
    if (process.env.NODE_ENV !== 'production') {
        if (!(0, inferno_shared_1.isFunction)(render)) {
            (0, inferno_shared_1.warning)(`forwardRef requires a render function but was given ${render === null ? 'null' : typeof render}.`);
            return;
        }
    }
    return {
        render,
    };
}
function unmountRef(ref) {
    if (!(0, inferno_shared_1.isNullOrUndef)(ref)) {
        if (!(0, common_1.safeCall1)(ref, null) && ref.current) {
            ref.current = null;
        }
    }
}
function mountRef(ref, value, lifecycle) {
    if (!(0, inferno_shared_1.isNullOrUndef)(ref) && ((0, inferno_shared_1.isFunction)(ref) || ref.current !== void 0)) {
        lifecycle.push(() => {
            if (!(0, common_1.safeCall1)(ref, value) && ref.current !== void 0) {
                ref.current = value;
            }
        });
    }
}
