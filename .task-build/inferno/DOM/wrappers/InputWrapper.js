"use strict";
Object.defineProperty(exports, "__esModule", { value: true });
exports.isCheckedType = isCheckedType;
exports.inputEvents = inputEvents;
exports.applyValueInput = applyValueInput;
const inferno_shared_1 = require("../../../inferno-shared/index.js");
const wrapper_1 = require("./wrapper");
const attachEvent_1 = require("../events/attachEvent");
function isCheckedType(type) {
    return type === 'checkbox' || type === 'radio';
}
const onTextInputChange = (0, wrapper_1.createWrappedFunction)('onInput', applyValueInput);
const wrappedOnChange = (0, wrapper_1.createWrappedFunction)(['onClick', 'onChange'], applyValueInput);
function stopPropagationWrapper(event) {
    event.stopPropagation();
}
stopPropagationWrapper.wrapped = true;
function inputEvents(dom, nextPropsOrEmpty) {
    if (isCheckedType(nextPropsOrEmpty.type)) {
        (0, attachEvent_1.attachEvent)(dom, 'change', wrappedOnChange);
        (0, attachEvent_1.attachEvent)(dom, 'click', stopPropagationWrapper);
    }
    else {
        (0, attachEvent_1.attachEvent)(dom, 'input', onTextInputChange);
    }
}
function applyValueInput(nextPropsOrEmpty, dom) {
    const type = nextPropsOrEmpty.type;
    const value = nextPropsOrEmpty.value;
    const checked = nextPropsOrEmpty.checked;
    const multiple = nextPropsOrEmpty.multiple;
    const defaultValue = nextPropsOrEmpty.defaultValue;
    const hasValue = !(0, inferno_shared_1.isNullOrUndef)(value);
    if (type != null && type !== dom.type) {
        dom.setAttribute('type', type);
    }
    if (!(0, inferno_shared_1.isNullOrUndef)(multiple) && multiple !== dom.multiple) {
        dom.multiple = multiple;
    }
    if (!(0, inferno_shared_1.isNullOrUndef)(defaultValue) && !hasValue) {
        dom.defaultValue = defaultValue + '';
    }
    if (isCheckedType(type)) {
        if (hasValue) {
            dom.value = value;
        }
        if (!(0, inferno_shared_1.isNullOrUndef)(checked)) {
            dom.checked = checked;
        }
    }
    else {
        if (hasValue && dom.value !== value) {
            dom.defaultValue = value;
            dom.value = value;
        }
        else if (!(0, inferno_shared_1.isNullOrUndef)(checked)) {
            dom.checked = checked;
        }
    }
}
