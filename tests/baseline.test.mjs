import test from 'node:test';import assert from 'node:assert/strict';
import {createInstance} from '../src/index.js';import FileBackend from '../app/file-backend.mjs';
const options={lng:'ru',fallbackLng:['en'],ns:['ui','plugin'],defaultNS:'ui',load:'languageOnly',initAsync:false};
test('real connector loads a single shared pair and waits for its file',async()=>{
 const backend=new FileBackend();const release=backend.hold('en','plugin');const i18n=createInstance().use(backend);let settled=false;
 const ready=i18n.init({...options}).then(()=>{settled=true;});await backend.waitFor('en','plugin');
 await Promise.resolve();assert.equal(settled,false);assert.equal(i18n.services.backendConnector.state['en|plugin'],1);
 const duplicate=new Promise(resolve=>i18n.services.backendConnector.load(['en'],['plugin'],resolve));
 assert.equal(backend.reads.filter(x=>x==='en|plugin').length,1);release();await Promise.all([ready,duplicate]);
 assert.equal(i18n.hasLoadedNamespace('plugin'),true);assert.deepEqual(new Set(backend.reads),new Set(['ru|ui','ru|plugin','en|ui','en|plugin']));
 assert.equal(i18n.services.backendConnector.state['en|plugin'],2);console.log('I18N_BASELINE_PAIR_COALESCE_WAIT');
});
test('plural fallback and nested namespace run through Translator',async()=>{
 const i18n=createInstance().use(new FileBackend());await i18n.init({...options});
 let d=i18n.t('ui:files',{count:2,returnDetails:true});assert.equal(d.res,'2 files');assert.equal(d.usedLng,'en');assert.equal(d.usedNS,'ui');assert.equal(d.exactUsedKey,'files_other');
 assert.equal(i18n.t('ui:files',{count:1}),'1 файл');assert.equal(i18n.t('ui:summary',{n:2}),'Summary: 2 plugin files');
 assert.equal(i18n.exists('plugin:files',{count:2}),true);console.log('I18N_BASELINE_PLURAL_NESTED');
});
test('languageChanged observes committed translation and fixedT stays bound',async()=>{
 const backend=new FileBackend();const i18n=createInstance().use(backend);await i18n.init({...options});const fixed=i18n.getFixedT('ru','ui');
 const observations=[];i18n.on('languageChanged',lng=>observations.push([lng,i18n.t('ui:files',{count:2})]));
 await i18n.changeLanguage('ar');assert.equal(i18n.language,'ar');assert.deepEqual(observations,[['ar','2 files']]);
 assert.equal(fixed('files',{count:1}),'1 файл');assert.equal(i18n.t('plugin:files',{count:2}),'2 plugin files');console.log('I18N_BASELINE_SWITCH_FIXED');
});
test('clone shares resources while keeping translator language separate',async()=>{
 const i18n=createInstance().use(new FileBackend());await i18n.init({...options});const clone=i18n.cloneInstance({lng:'en',initAsync:false});await clone.initPromise;
 await clone.changeLanguage('en');assert.equal(clone.store,i18n.store);assert.equal(clone.t('ui:files',{count:1}),'1 file');assert.equal(i18n.t('ui:files',{count:1}),'1 файл');
 clone.addResource('en','ui','later','Shared');assert.equal(i18n.t('ui:later'),'Shared');assert.equal(i18n.language,'ru');console.log('I18N_BASELINE_CLONE_STORE');
});
