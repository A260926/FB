let promise;
export function loadArchitect(){
 if(!promise){requirejs.config({baseUrl:'/',paths:{architect:'vendor/architect/architect',events:'vendor/events/amd'}});
  promise=new Promise((resolve,reject)=>requirejs(['architect'],resolve,reject));}
 return promise;
}
