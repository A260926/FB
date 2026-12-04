import { JSDOM } from '../.task-deps/node_modules/jsdom/lib/api.js';
const dom = new JSDOM('<!doctype html><div></div>', { pretendToBeVisual: true, runScripts: 'outside-only' });
const w = dom.window;
console.log('DataTransfer:', typeof w.DataTransfer);
console.log('ClipboardEvent:', typeof w.ClipboardEvent);
console.log('InputEvent:', typeof w.InputEvent);
