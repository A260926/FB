import com.jme3.material.*;
import com.jme3.material.logic.DefaultTechniqueDefLogic;
import com.jme3.math.*;
import com.jme3.renderer.*;
import com.jme3.scene.*;
import com.jme3.collision.*;
import java.lang.reflect.*;
public final class Baseline {
 public static Mesh tetra(){Mesh m=new Mesh();m.setBuffer(VertexBuffer.Type.Position,3,new float[]{0,0,0,1,0,0,0,1,0,0,0,1});m.setBuffer(VertexBuffer.Type.Index,3,new int[]{0,2,1,0,1,3,0,3,2,1,2,3});m.updateBound();return m;}
 public static Material material(){return new Material(new MaterialDef(null,"section-start"));}
 public static void need(boolean value,String message){if(!value)throw new AssertionError(message);}
 public static void main(String[] args){
  Mesh mesh=tetra();Geometry a=new Geometry("a",mesh),b=new Geometry("b",mesh);a.setMaterial(material());b.setMaterial(a.getMaterial());b.setLocalTranslation(3,0,0);Node root=new Node("root");root.attachChild(a);root.attachChild(b);root.updateGeometricState();
  Camera camera=new Camera(64,64);camera.setFrustumPerspective(60,1,.1f,100);camera.setLocation(new Vector3f(2,2,2));camera.lookAt(Vector3f.ZERO,Vector3f.UNIT_Y);camera.update();Matrix4f before=camera.getProjectionMatrix().clone();camera.setClipPlane(new Plane(Vector3f.UNIT_X,.25f),Plane.Side.Negative);need(!before.equals(camera.getProjectionMatrix()),"projection clip active");
  CollisionResults hits=new CollisionResults();a.collideWith(new Ray(new Vector3f(2,.1f,.1f),new Vector3f(-1,0,0)),hits);need(hits.size()>0,"original surface ray");float x=hits.getClosestCollision().getContactPoint().x;need(Math.abs(x-.8f)<1e-5f,"original uncut surface");need(a.getMesh()==b.getMesh()&&mesh.getTriangleCount()==4,"source mesh preserved");
  int[] draws={0};Renderer r=(Renderer)Proxy.newProxyInstance(Baseline.class.getClassLoader(),new Class<?>[]{Renderer.class},(proxy,method,values)->{if(method.getName().equals("renderMesh")){need(values[0]==mesh&&((Integer)values[2])==1,"real submission");draws[0]++;}return null;});DefaultTechniqueDefLogic.renderMeshFromGeometry(r,a);need(draws[0]==1,"production submission called");
  System.out.println("BASELINE_SECTION_START_OK sourceTriangles=4 sharedMesh=true rayX=0.8 projectionOnly=true draws=1");
 }
}
