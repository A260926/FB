import assert from 'node:assert/strict';
import {createDocument} from './dom.mjs';
import * as P from '../src/index.js';
import * as hooks from '../hooks/src/index.js';
const doc=createDocument();globalThis.document=doc;
const root=doc.createElement('div');doc.body.appendChild(root);
const ctx=P.createContext({left:7,right:0});let renders=0;
function Reader(){const value=hooks.useContext(ctx);renders++;return P.h('span',null,String(value.left));}
const child=P.h(Reader);
P.render(P.h(ctx.Provider,{value:{left:1,right:0}},child),root);
assert.equal(root.textContent,'1');assert.equal(renders,1);const identity=root.firstChild;
P.render(P.h(ctx.Provider,{value:{left:1,right:9}},child),root);await Promise.resolve();await Promise.resolve();
assert.equal(root.textContent,'1');assert.equal(root.firstChild,identity);assert.equal(renders,2);
console.log('PROVIDER_VALUE_PROPAGATES_OK');console.log('UNSELECTED_FIELD_STILL_RERENDERS');
P.render(P.h(ctx.Provider,{value:{left:2,right:9}},child),root);await Promise.resolve();await Promise.resolve();assert.equal(root.textContent,'2');assert.equal(renders,3);console.log('CHANGED_FIELD_AND_IDENTITY_OK');
P.render(null,root);assert.equal(root.childNodes.length,0);const before=renders;
const other=doc.createElement('div');P.render(P.h(ctx.Provider,{value:{left:3,right:0}},null),other);await Promise.resolve();assert.equal(renders,before);
P.render(P.h(Reader),root);assert.equal(root.textContent,'7');console.log('DEFAULT_CONTEXT_AND_UNMOUNT_OK');
assert.equal(typeof hooks.useContextSelector,'undefined');console.log('SELECTOR_API_ABSENT');P.render(null,root);P.render(null,other);
