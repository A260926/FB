import fs from 'node:fs/promises';
import {capture} from './capture.mjs';
export class Profiles {
 constructor(){this.records=new Map();this.next=1;}
 add(profile){const id=String(this.next++);this.records.set(id,structuredClone(profile));return id;}
 get(id){const p=this.records.get(id);if(!p)throw new Error('unknown profile');return structuredClone(p);}
 async capture(){return this.add(await capture());}
 async loadFixture(){return this.add(JSON.parse(await fs.readFile('fixtures/recursive.cpuprofile','utf8')));}
 summary(id){const p=this.get(id);return {id,duration:p.endTime-p.startTime,samples:p.samples.length,nodes:p.nodes.length};}
 async analyze(id,selection){const {analyze}=await import('./attribution.mjs');return analyze(this.get(id),selection);}
}
