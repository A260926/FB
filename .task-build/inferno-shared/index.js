"use strict";
Object.defineProperty(exports, "__esModule", { value: true });
exports.isArray = exports.ERROR_MSG = void 0;
exports.isStringOrNumber = isStringOrNumber;
exports.isNullOrUndef = isNullOrUndef;
exports.isInvalid = isInvalid;
exports.isFunction = isFunction;
exports.isString = isString;
exports.isNumber = isNumber;
exports.isNull = isNull;
exports.isUndefined = isUndefined;
exports.throwError = throwError;
exports.warning = warning;
exports.hoistStaticProperties = hoistStaticProperties;
exports.isValidElement = isValidElement;
const inferno_vnode_flags_1 = require("../inferno-vnode-flags/index.js");
exports.ERROR_MSG = 'a runtime error occured! Use Inferno in development environment to find the error.';
exports.isArray = Array.isArray;
function isStringOrNumber(o) {
    const type = typeof o;
    return type === 'string' || type === 'number';
}
function isNullOrUndef(o) {
    return o === void 0 || o === null;
}
function isInvalid(o) {
    return o === null || o === false || o === true || o === void 0;
}
function isFunction(o) {
    return typeof o === 'function';
}
function isString(o) {
    return typeof o === 'string';
}
function isNumber(o) {
    return typeof o === 'number';
}
function isNull(o) {
    return o === null;
}
function isUndefined(o) {
    return o === void 0;
}
function throwError(message) {
    if (!message) {
        message = exports.ERROR_MSG;
    }
    throw new Error(`Inferno Error: ${message}`);
}
function warning(message) {
    console.error(message);
}
const KNOWN_STATICS = {
    childContextTypes: true,
    contextType: true,
    contextTypes: true,
    defaultProps: true,
    displayName: true,
    getDefaultProps: true,
    getDerivedStateFromError: true,
    getDerivedStateFromProps: true,
    mixins: true,
    propTypes: true,
    type: true,
    // KNOWN STATICS
    name: true,
    length: true,
    prototype: true,
    caller: true,
    callee: true,
    arguments: true,
    arity: true,
};
function hoistStaticProperties(targetComponent, sourceComponent) {
    // don't hoist over string (html) components
    const keys = Object.getOwnPropertyNames(sourceComponent);
    for (let i = 0, len = keys.length; i < len; ++i) {
        const key = keys[i];
        if (!KNOWN_STATICS[key]) {
            targetComponent[key] = sourceComponent[key];
        }
    }
}
// Takes any value, the published typings of inferno-shared must not import inferno
function isValidElement(obj) {
    const isValidObject = typeof obj === 'object' && !isNull(obj);
    if (!isValidObject) {
        return false;
    }
    const flags = obj.flags;
    return (flags & (inferno_vnode_flags_1.VNodeFlags.Component | inferno_vnode_flags_1.VNodeFlags.Element)) > 0;
}
