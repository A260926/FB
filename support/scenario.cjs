const {createDesktop}=require('./platform.cjs');
function component(value){return {type:'component',componentType:'editor',title:String(value),componentState:{value}};}
function setup(){
 const desktop=createDesktop(), main=desktop.realm();
 main.layout.loadLayout({root:{type:'row',content:[component(11),component(22),component(33)]}});
 const a=main.layout.createPopoutFromContentItem(main.layout.rootItem.contentItems[1].contentItems[0],{left:10,top:20,width:500,height:300},'return-A',1);desktop.tick();
 const ar=desktop.realms.find(r=>r.layout===a.getGlInstance());
 ar.layout.loadLayout({root:{type:'row',content:[component(101),component(202),component(303),component(404)]}});
 const b=ar.layout.createPopoutFromContentItem(ar.layout.rootItem.contentItems[1].contentItems[0],{left:30,top:40,width:400,height:250},'return-B',1);desktop.tick();
 const c=ar.layout.createPopoutFromContentItem(ar.layout.rootItem.contentItems[1].contentItems[0],{left:50,top:60,width:450,height:260},'return-C',1);desktop.tick();
 return {desktop,main,a,ar,b,c,br:desktop.realms.find(r=>r.layout===b.getGlInstance()),cr:desktop.realms.find(r=>r.layout===c.getGlInstance())};
}
module.exports={setup,component};
