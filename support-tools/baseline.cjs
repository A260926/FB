// Headless current-behavior baseline. Does not implement vertex snapping.
const fs=require('node:fs'),vm=require('node:vm'),path=require('node:path'),assert=require('node:assert/strict');
const root=path.resolve(__dirname,'..');
const c=vm.createContext({console,performance,assert,Float32Array,Float64Array,Uint8Array,Uint16Array,Uint32Array,Int8Array,Int16Array,Int32Array,ArrayBuffer,setTimeout,clearTimeout});
c.window=c;c.self=c;c.document={};
for(const f of ['external/gl-matrix-min.js','external/litegl.js','src/rendeer.js','src/rendeer-gizmo.js'])vm.runInContext(fs.readFileSync(path.join(root,f),'utf8'),c,{filename:f});
vm.runInContext(`
function close(actual,expected,epsilon=1e-5){assert.equal(actual.length,expected.length);for(var i=0;i<actual.length;i++)assert.ok(Math.abs(actual[i]-expected[i])<epsilon,actual+' != '+expected);}
var parent=new RD.SceneNode(),child=new RD.SceneNode();parent.position=[1,0,0];child.position=[2,0,0];parent.addChild(child);
var gizmo=new RD.Gizmo();gizmo.setTargets([parent,child,parent]);assert.equal(gizmo.targets.length,2);assert.equal(gizmo.getTargetBaseNodes().length,1);
var originalChild=Array.from(child.transform);gizmo.applyTranslation([1,2,0]);close(parent.position,[2,2,0]);close(child.getGlobalPosition(),[4,2,0]);close(child.transform,originalChild);
gizmo.saveTargetTransforms();var snapshot=Array.from(parent.transform);gizmo._selected_action='drag';gizmo.applyTranslation([2,0,0]);gizmo.cancel();close(parent.transform,snapshot);assert.equal(gizmo._selected_action,null);
var camera=new RD.Camera();camera.perspective(60,800/600,0.1,100);camera.lookAt([0,0,10],[0,0,0],[0,1,0]);
var viewport=[0,0,800,600];var screen=camera.project([0,0,0],viewport);close(screen.slice(0,2),[400,300]);
var ray=camera.getRay(400,300,viewport);assert.ok(ray.testPlane([0,0,0],[0,0,1]));close(ray.collision_point,[0,0,0]);
var mesh=GL.Mesh.load({vertices:new Float32Array([-1,-1,0,1,-1,0,0,1,0]),triangles:new Uint16Array([0,1,2])},{no_gl:true});
gl={meshes:{triangle:mesh},viewport_data:viewport};
var scene=new RD.Scene(),n=new RD.SceneNode();n.mesh='triangle';n.flags.two_sided=true;scene.root.addChild(n);
var result=vec3.create();assert.equal(scene.testRay(ray,result,100,0xFFFF,true),n);close(result,[0,0,0]);
var second=new RD.SceneNode();second.mesh='triangle';second.position=[3,0,0];second.flags.two_sided=true;scene.root.addChild(second);
var sp=camera.project([3,0,0],viewport),ray2=camera.getRay(sp[0],sp[1],viewport);assert.equal(scene.testRay(ray2,result,100,0xFFFF,true),second);close(result,[3,0,0],1e-4); // Float32 projection/unprojection round trip
var scaledParent=new RD.SceneNode(),offsetChild=new RD.SceneNode();scaledParent.position=[1,0,0];scaledParent.scaling=[2,3,4];offsetChild.position=[1,1,1];scaledParent.addChild(offsetChild);close(offsetChild.getGlobalPosition(),[3,3,4]);
console.log('CURRENT_GIZMO_OK hierarchy_once=1 snapshot_cancel=1 camera_ray=1 triangle_hit=1 shared_mesh=1 point_world=1');
`,c,{filename:'support-tools/current-behavior'});
