export default class HttpBackend {
 type='backend';callbackApi=true;reads=[];
 read(lng,ns,callback){const key=lng+'|'+ns;this.reads.push(key);document.dispatchEvent(new CustomEvent('backend-read',{detail:key}));fetch('/fixtures/locales/'+encodeURIComponent(lng)+'/'+encodeURIComponent(ns)+'.json').then(r=>{if(!r.ok)throw Error(r.status+' '+key);return r.json();}).then(data=>callback(null,data),error=>callback(error,false));}
}
