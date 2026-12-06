"use strict";
Object.defineProperty(exports, "__esModule", { value: true });
exports.ChildFlags = exports.VNodeFlags = void 0;
/* If editing these values check babel-plugin-also */
/*
 * The JSX plugins write the flags of each vNode into the compiled code as one number, and Inferno's own code
 * tests them with numbers too. The bits that compiled apps and Inferno use most have the lowest values.
 * The values changed in v10, so JSX must be compiled by the v10 plugins.
 */
var VNodeFlags;
(function (VNodeFlags) {
    VNodeFlags[VNodeFlags["Unknown"] = 0] = "Unknown";
    VNodeFlags[VNodeFlags["HtmlElement"] = 1] = "HtmlElement";
    /*
     * These bits hold the shape of the vNode's children, so a vNode has no field for it. A created vNode
     * has exactly one of them set. They are the ChildFlags of the same name, at other values.
     */
    VNodeFlags[VNodeFlags["HasTextChildren"] = 2] = "HasTextChildren";
    VNodeFlags[VNodeFlags["HasNonKeyedChildren"] = 4] = "HasNonKeyedChildren";
    VNodeFlags[VNodeFlags["HasVNodeChildren"] = 8] = "HasVNodeChildren";
    VNodeFlags[VNodeFlags["HasInvalidChildren"] = 16] = "HasInvalidChildren";
    VNodeFlags[VNodeFlags["HasKeyedChildren"] = 32] = "HasKeyedChildren";
    VNodeFlags[VNodeFlags["SvgElement"] = 64] = "SvgElement";
    VNodeFlags[VNodeFlags["ComponentClass"] = 128] = "ComponentClass";
    VNodeFlags[VNodeFlags["Fragment"] = 256] = "Fragment";
    VNodeFlags[VNodeFlags["InputElement"] = 512] = "InputElement";
    VNodeFlags[VNodeFlags["Text"] = 1024] = "Text";
    VNodeFlags[VNodeFlags["TextareaElement"] = 2048] = "TextareaElement";
    VNodeFlags[VNodeFlags["SelectElement"] = 4096] = "SelectElement";
    VNodeFlags[VNodeFlags["ComponentFunction"] = 8192] = "ComponentFunction";
    VNodeFlags[VNodeFlags["Portal"] = 16384] = "Portal";
    VNodeFlags[VNodeFlags["ForwardRef"] = 32768] = "ForwardRef";
    VNodeFlags[VNodeFlags["InUse"] = 65536] = "InUse";
    VNodeFlags[VNodeFlags["ContentEditable"] = 131072] = "ContentEditable";
    /* Development only: the keys of the vNode's children have been validated */
    VNodeFlags[VNodeFlags["Validated"] = 262144] = "Validated";
    VNodeFlags[VNodeFlags["Normalized"] = 524288] = "Normalized";
    // newComponentVNode finds out whether the type is a class, a function or a forwardRef, a vNode never keeps this
    VNodeFlags[VNodeFlags["ComponentUnknown"] = 0] = "ComponentUnknown";
    /* Masks */
    VNodeFlags[VNodeFlags["ChildFlagsMask"] = 62] = "ChildFlagsMask";
    VNodeFlags[VNodeFlags["ForwardRefComponent"] = 40960] = "ForwardRefComponent";
    VNodeFlags[VNodeFlags["FormElement"] = 6656] = "FormElement";
    VNodeFlags[VNodeFlags["Element"] = 6721] = "Element";
    VNodeFlags[VNodeFlags["Component"] = 8320] = "Component";
    VNodeFlags[VNodeFlags["DOMRef"] = 24129] = "DOMRef";
    VNodeFlags[VNodeFlags["InUseOrNormalized"] = 589824] = "InUseOrNormalized";
    VNodeFlags[VNodeFlags["ClearInUse"] = -65537] = "ClearInUse";
    VNodeFlags[VNodeFlags["ClearOnClone"] = -327681] = "ClearOnClone";
    VNodeFlags[VNodeFlags["MultipleChildren"] = 36] = "MultipleChildren";
    VNodeFlags[VNodeFlags["ClearChildFlags"] = -63] = "ClearChildFlags";
    // A new vNode made from another vNode's flags must not take its children's shape, its validation or
    // the state of its mounted copy: a copy with InUse would be mounted through a clone of its own
    VNodeFlags[VNodeFlags["ClearOnCopy"] = -852031] = "ClearOnCopy";
    // Patching ignores these bits when it compares the types of two vNodes, children change in place
    VNodeFlags[VNodeFlags["IgnoredByPatch"] = 786494] = "IgnoredByPatch";
    VNodeFlags[VNodeFlags["ComponentKnown"] = 8320] = "ComponentKnown";
})(VNodeFlags || (exports.VNodeFlags = VNodeFlags = {}));
// The shape of the children as the deprecated createVNode and createFragment take it
// Combinations are not possible, its bitwise only to reduce vNode size
var ChildFlags;
(function (ChildFlags) {
    ChildFlags[ChildFlags["UnknownChildren"] = 0] = "UnknownChildren";
    /* Second set of bits define shape of children */
    ChildFlags[ChildFlags["HasInvalidChildren"] = 1] = "HasInvalidChildren";
    ChildFlags[ChildFlags["HasVNodeChildren"] = 2] = "HasVNodeChildren";
    ChildFlags[ChildFlags["HasNonKeyedChildren"] = 4] = "HasNonKeyedChildren";
    ChildFlags[ChildFlags["HasKeyedChildren"] = 8] = "HasKeyedChildren";
    ChildFlags[ChildFlags["HasTextChildren"] = 16] = "HasTextChildren";
    ChildFlags[ChildFlags["MultipleChildren"] = 12] = "MultipleChildren";
})(ChildFlags || (exports.ChildFlags = ChildFlags = {}));
