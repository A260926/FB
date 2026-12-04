import { JSDOM } from '../.task-deps/node_modules/jsdom/lib/api.js';
const dom = new JSDOM('<!doctype html><div id="d" contenteditable="true"></div>', { pretendToBeVisual: true, runScripts: 'outside-only' });
const w = dom.window, doc = w.document;
const el = doc.getElementById('d');
let got = null;
el.addEventListener('input', e => { got = { inputType: e.inputType, type: e.type }; });
el.dispatchEvent(new w.InputEvent('input', { bubbles: true, inputType: 'historyUndo' }));
console.log('handler got:', got);
