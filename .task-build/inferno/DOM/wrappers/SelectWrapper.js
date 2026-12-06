"use strict";
Object.defineProperty(exports, "__esModule", { value: true });
exports.selectEvents = selectEvents;
exports.applyValueSelect = applyValueSelect;
const inferno_shared_1 = require("../../../inferno-shared/index.js");
const inferno_vnode_flags_1 = require("../../../inferno-vnode-flags/index.js");
const common_1 = require("../utils/common");
const wrapper_1 = require("./wrapper");
const attachEvent_1 = require("../events/attachEvent");
function updateChildOptions(vNode, value) {
    if (vNode.type === 'option') {
        updateChildOption(vNode, value);
    }
    else {
        const children = vNode.children;
        const flags = vNode.flags;
        if ((flags & inferno_vnode_flags_1.VNodeFlags.ComponentClass) !== 0) {
            updateChildOptions(children.$LI, value);
        }
        else if ((flags & inferno_vnode_flags_1.VNodeFlags.ComponentFunction) !== 0) {
            updateChildOptions(children, value);
        }
        else if ((flags & inferno_vnode_flags_1.VNodeFlags.HasVNodeChildren) !== 0) {
            updateChildOptions(children, value);
        }
        else if ((flags & inferno_vnode_flags_1.VNodeFlags.MultipleChildren) !== 0) {
            for (let i = 0, len = children.length; i < len; ++i) {
                const child = children[i];
                updateChildOptions(child, value);
            }
        }
    }
}
function updateChildOption(vNode, value) {
    const props = vNode.props ?? common_1.EMPTY_OBJ;
    const dom = vNode.dom;
    let propsValue = props.value;
    if ((0, inferno_shared_1.isNullOrUndef)(propsValue)) {
        // Without a value the browser uses the text of the option
        propsValue = dom.value;
    }
    else {
        // we do this as multiple prop may have changed
        dom.value = propsValue;
    }
    if (propsValue === value || ((0, inferno_shared_1.isArray)(value) && value.includes(propsValue))) {
        dom.selected = true;
    }
    else if (!(0, inferno_shared_1.isNullOrUndef)(value) || !(0, inferno_shared_1.isNullOrUndef)(props.selected)) {
        dom.selected = Boolean(props.selected);
    }
}
const onSelectChange = (0, wrapper_1.createWrappedFunction)('onChange', applyValueSelect);
function selectEvents(dom) {
    (0, attachEvent_1.attachEvent)(dom, 'change', onSelectChange);
}
function applyValueSelect(nextPropsOrEmpty, dom, mounting, vNode) {
    const multiplePropInBoolean = Boolean(nextPropsOrEmpty.multiple);
    if (!(0, inferno_shared_1.isNullOrUndef)(nextPropsOrEmpty.multiple) &&
        multiplePropInBoolean !== dom.multiple) {
        dom.multiple = multiplePropInBoolean;
    }
    const index = nextPropsOrEmpty.selectedIndex;
    if (index === -1) {
        dom.selectedIndex = -1;
    }
    if ((vNode.flags & inferno_vnode_flags_1.VNodeFlags.HasInvalidChildren) === 0) {
        let value = nextPropsOrEmpty.value;
        if ((0, inferno_shared_1.isNumber)(index) && index > -1 && !(0, inferno_shared_1.isNullOrUndef)(dom.options[index])) {
            value = dom.options[index].value;
        }
        if (mounting && (0, inferno_shared_1.isNullOrUndef)(value)) {
            value = nextPropsOrEmpty.defaultValue;
        }
        updateChildOptions(vNode, value);
    }
}
