import {loadArchitect}from './architect.js';import {environment}from './plugins.js';
export async function createHost({input,controls={},root=document.createElement('main')}={}){
 input=input||await(await fetch('/fixtures/workspace.json')).json();const env=environment(input,controls),architect=await loadArchitect();
 const config=await new Promise((resolve,reject)=>architect.resolveConfig([{packagePath:'demos/browser/plugins/math'},{packagePath:'demos/browser/plugins/app'},...env.catalogue],(e,c)=>e?reject(e):resolve(c)));
 const app=await new Promise((resolve,reject)=>architect.createApp(config,(e,a)=>e?reject(e):resolve(a)));
 const host={app,root,env,render(){
  const text=app.getService('toolbar').render(),node=app.getService('preview').node;
  if(root.firstChild!==node)root.replaceChildren(node);root.dataset.toolbar=app.getService('toolbar').id;root.dataset.status=app.getService('status').text;return text;
 },async replace(version){return app.replacePlugin('plugins/palette',env.palette(version));},
 additional(){return new Promise((resolve,reject)=>app.loadAdditionalPlugins([{packagePath:'plugins/extra',provides:['extra'],consumes:['toolbar'],setup(o,i,r){r(null,{extra:{render:()=>i.toolbar.render()}});}}],e=>e?reject(e):resolve(app.getService('extra'))));},
 destroy(){return app.destroy();}};
 app.on('replaced',()=>host.render());return host;
}
