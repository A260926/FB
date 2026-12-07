import Menubar from "../src/menubar.js";
export const style = `ul {list-style:none;margin:0;padding:0} .menubar {display:flex;width:max-content;background:#eef}
li {position:relative} a {display:block;padding:10px 16px;min-width:100px;color:#112;text-decoration:none}
a:focus {outline:3px solid #27c} ul ul {position:absolute;top:100%;left:0;background:#eee;min-width:140px}
ul ul ul {top:0;left:100%} ul.hide {display:none} ul.show {display:block} body {font:16px sans-serif;padding:30px}`;
export function fixture(prefix = "one", options = {}) {
 const host = document.createElement("nav"); host.setAttribute("aria-label", prefix + " actions");
 host.innerHTML = `<ul class="menubar"><li class="dropdown"><a id="${prefix}-file" href="#file">File</a><ul><li class="dropdown"><a id="${prefix}-export" href="#export">Export</a><ul><li><a id="${prefix}-pdf" href="#pdf">PDF</a></li><li><a id="${prefix}-svg" href="#svg">SVG</a></li></ul></li><li class="dropdown"><a id="${prefix}-share" href="#share">Share</a><ul><li><a id="${prefix}-link" href="#link">Link</a></li></ul></li></ul></li><li class="dropdown"><a id="${prefix}-edit" href="#edit">Edit</a><ul><li><a id="${prefix}-copy" href="#copy">Copy</a></li></ul></li></ul>`;
 document.body.append(host);
 const menu = new Menubar({menuElement:host.firstElementChild,hoverType:"dynamic",enterDelay:0,leaveDelay:0,transitionDuration:0,...options});
 return {host,menu,node:id=>document.getElementById(prefix+"-"+id)};
}
export const settle = () => new Promise(resolve => setTimeout(resolve, 60));
export function key(node, key) {for (const type of ["keydown","keyup"]) node.dispatchEvent(new KeyboardEvent(type,{key,bubbles:true,cancelable:true}));}
export function pointer(node, type, x = 10, y = 10) {node.dispatchEvent(new PointerEvent(type,{pointerType:"mouse",pointerId:1,clientX:x,clientY:y,bubbles:type==="pointermove"}));}
