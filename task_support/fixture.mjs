import {Scene} from '../src/scenes/Scene.js';
import {LOD} from '../src/objects/LOD.js';
import {Mesh} from '../src/objects/Mesh.js';
import {PlaneGeometry} from '../src/geometries/PlaneGeometry.js';
import {MeshBasicMaterial} from '../src/materials/MeshBasicMaterial.js';
import {PerspectiveCamera} from '../src/cameras/PerspectiveCamera.js';
import {Sphere} from '../src/math/Sphere.js';
import {Vector3} from '../src/math/Vector3.js';
export function fixture(){
 const scene=new Scene(),lod=new LOD();
 const high=new Mesh(new PlaneGeometry(1,1),new MeshBasicMaterial()),low=new Mesh(new PlaneGeometry(1,1),new MeshBasicMaterial());
 high.name='high';low.name='low';lod.addLevel(high,0);lod.addLevel(low,10,.1);scene.add(lod);
 const a=new PerspectiveCamera(90,1,1,100),b=a.clone();a.position.z=9;b.position.z=13;
 lod.referenceSphere=new Sphere(new Vector3(),1);return {scene,lod,high,low,a,b};
}
