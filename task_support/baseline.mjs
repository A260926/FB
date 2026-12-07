export default async function({check,env}){
 const {document,box,LeafletMap,Marker,DivIcon,DomUtil}=env;
 const host=box(document.createElement('div'),1024,512);document.body.append(host);
 const map=new LeafletMap(host,{center:[0,0],zoom:0,zoomAnimation:false,fadeAnimation:false,markerZoomAnimation:false,attributionControl:false,zoomControl:false,trackResize:false});
 check.equal(map.getSize().x,1024);check.equal(map.getPixelWorldBounds().getSize().x,256);
 const marker=new Marker([0,0],{icon:new DivIcon({html:'A',iconSize:[20,20]}),draggable:true}).addTo(map);
 const pane=map.getPane('markerPane');
 check.equal(pane.children.length,1);check.equal(map.hasLayer(marker),true);
 const p=DomUtil.getPosition(marker.getElement());check.near(p.x,512);check.near(p.y,256);
 console.log('normal viewport=1024 world=256 markerIcons=1 position=512,256');
 marker.setLatLng([0,90]);const moved=DomUtil.getPosition(marker.getElement());check.near(moved.x,576);check.equal(marker.getLatLng().lng,90);
 console.log('normal setLatLng longitude=90 projectedX=576');
 marker.setOpacity(0.4);check.near(Number(marker.getElement().style.opacity),0.4);
 const copies=[-2,-1,0,1,2].map(k=>map.latLngToContainerPoint([0,90+360*k]).x).filter(x=>x>=0&&x<1024);
 check.equal(copies.length,4);check.equal(pane.children.length,1);
 console.log('existing repeat unavailable visibleWorldAnchors=4 actualIcons=1');
 marker.remove();check.equal(pane.children.length,0);check.equal(map.hasLayer(marker),false);
 map.remove();console.log('BASELINE_OK');
}
