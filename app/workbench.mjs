import {schema} from './schema.mjs';import {createReviewController} from './controller.mjs';import {renderReview} from './render.mjs';import {Transform} from '../build/index.js';
let controller;const view=document.querySelector('#view'),status=document.querySelector('#status');
function redraw(){view.innerHTML=renderReview(controller.snapshot());document.querySelector('#undo').disabled=!controller.undo;document.querySelector('#redo').disabled=!controller.redo;}
async function load(){const f=await fetch('/fixtures/review.json').then(r=>r.json());controller=createReviewController(schema.nodeFromJSON(f.doc),f.annotations);redraw();status.textContent='已载入';}
function action(fn){try{fn();redraw();status.textContent='已应用';}catch(e){status.textContent=e.message;}}
document.querySelector('#split').onclick=()=>action(()=>{const doc=schema.nodeFromJSON(controller.snapshot().doc);controller.apply(new Transform(doc).split(9).steps.map(s=>s.toJSON()));});
document.querySelector('#apply').onclick=()=>action(()=>controller.apply(JSON.parse(document.querySelector('#steps').value)));
document.querySelector('#undo').onclick=()=>action(()=>controller.undo());document.querySelector('#redo').onclick=()=>action(()=>controller.redo());document.querySelector('#reload').onclick=load;await load();
