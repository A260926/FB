// MIT. Consume the requested keyed object selection through normal bindings.
import assert from 'node:assert/strict';
document.body.innerHTML='<div id="consumer"><select data-bind="options: rows, optionsText: \"name\", optionsKey: \"id\", value: selected"></select></div>';
const first={id:1,name:'first'},second={id:2,name:'old'};
const model={rows:ko.observableArray([first,second]),selected:ko.observable(second)};
const root=document.querySelector('#consumer');let seen=[];
try {
 ko.applyBindings(model,root);model.selected.subscribe(x=>seen.push(x));
 const replacement={id:2,name:'current'};model.rows([replacement,{id:1,name:'new first'}]);
 assert.equal(model.selected(),replacement);assert.equal(seen.length,1);assert.equal(seen[0],replacement);
 assert.equal(ko.selectExtensions.readValue(root.querySelector('select')),replacement);
 console.log('KEYED_SELECTION_CONSUMER_PASS');
} finally {ko.cleanNode(root);}
