import {setupDOM} from './dom.mjs';
export async function load(){
 const env=setupDOM();
 const {LeafletMap,Marker,DivIcon,DomUtil,EPSG3857,SimpleCRS}=await import('../src/Leaflet.js');
 return {...env,LeafletMap,Marker,DivIcon,DomUtil,EPSG3857,SimpleCRS};
}
