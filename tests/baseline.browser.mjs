import {check,equal,el,deepActive} from './helpers.mjs';
import {getFocusableEdges} from '/src/dom-utils.js';
export default async function(){
 const markers=[];const {outer,middle,top}=window.dialogs;
 el('launcher').focus();el('launcher').click();check(outer.shown,'delegated opener');equal(el('outer').hasAttribute('aria-hidden'),false,'visible');equal(deepActive().id,'outer-first','autofocus');markers.push('DIALOG_BASELINE_SHOW');
 el('outer-last').focus();await press('Tab');equal(deepActive().id,'outer-first','native Tab wraps');await press('Shift+Tab');equal(deepActive().id,'outer-last','native Shift Tab wraps');
 el('outside').focus();equal(deepActive().id,'outer-first','outside focus recaptured');markers.push('DIALOG_BASELINE_NATIVE_FOCUS');
 outer.hide();equal(deepActive().id,'launcher','return focus');
 const veto=e=>e.preventDefault();middle.on('show',veto);middle.show();check(!middle.shown,'cancel show');middle.off('show',veto);
 outer.show();outer.on('hide',veto);outer.hide();check(outer.shown,'cancel hide');outer.off('hide',veto);outer.hide();markers.push('DIALOG_BASELINE_CANCEL');
 top.show();const edges=getFocusableEdges(el('top'));equal(edges.map(x=>x.id),['top-first','top-last'],'edges');
 const card=el('top').querySelector('focus-card');card.shadowRoot.querySelector('#shadow-first').focus();equal(deepActive().id,'shadow-first','real shadow focus');
 el('top-last').focus();await press('Escape');check(!top.shown,'native Escape closes');markers.push('DIALOG_BASELINE_SHADOW_ESCAPE');
 return markers;
}
