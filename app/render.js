(function(root,factory){if(typeof module==='object'&&module.exports)module.exports=factory();else root.Views=factory();})(this,function(){
const escape=s=>String(s).replaceAll('&','&amp;').replaceAll('<','&lt;').replaceAll('>','&gt;').replaceAll('"','&quot;');
function renderCards(t,count){return '<h1>'+escape(t.t('greeting',{name:'Mira'}))+'</h1><p id="cart">'+escape(t.t('cart',{smart_count:count}))+'</p><p id="files">'+escape(t.t('files',{smart_count:count}))+'</p><button id="increment">+1</button>';}
return {escape,renderCards};
});
