"use strict";
Object.defineProperty(exports, "__esModule", { value: true });
exports.isSameInnerHTML = isSameInnerHTML;
function isSameInnerHTML(dom, innerHTML) {
    const temp = document.createElement('i');
    temp.innerHTML = innerHTML;
    return temp.innerHTML === dom.innerHTML;
}
