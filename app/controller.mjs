import {Step,Transform} from '../build/index.js';
export function createReviewController(doc,annotations=[]){
 let current=doc;
 return {
 apply(stepJSONs){const tr=new Transform(current);for(const json of stepJSONs)tr.step(Step.fromJSON(current.type.schema,json));current=tr.doc;return this.snapshot();},
 snapshot(){return {doc:current.toJSON(),annotations:structuredClone(annotations)};}
 };
}
