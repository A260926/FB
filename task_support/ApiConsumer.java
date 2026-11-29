import com.jme3.scene.*;
import com.jme3.scene.section.SweptSectionNode;
import com.jme3.scene.section.KineticCap;
import com.jme3.math.*;
public final class ApiConsumer {
 static double area(Geometry g){Mesh m=g.getMesh();Vector3f a=new Vector3f(),b=new Vector3f(),c=new Vector3f();double result=0;for(int i=0;i<m.getTriangleCount();i++){m.getTriangle(i,a,b,c);result+=b.subtract(a).cross(c.subtract(a)).length()*.5;}return result;}
 public static void main(String[] args)throws Exception{
  Class.forName("com.jme3.scene.section.KineticCap");
  Geometry src=new Geometry("consumer-source",Baseline.tetra());src.setMaterial(Baseline.material());src.updateGeometricState();
  SweptSectionNode node=new SweptSectionNode("cut",src,new Vector3f(1,2,3),.1,Baseline.material());
  Geometry cap=node.getCapGeometry(),surface=node.getSurfaceGeometry();Mesh cm=cap.getMesh(),sm=surface.getMesh();
  KineticCap state=node.getKineticCap();Baseline.need(state.getTriangleCount()==cm.getTriangleCount(),"live kinetic topology");
  double expected=.01*Math.sqrt(14)/12;Baseline.need(Math.abs(area(cap)-expected)<1e-6,"initial cap geometry");
  node.advanceTo(.2);node.updateGeometricState();
  Baseline.need(node.getCapGeometry()==cap&&cap.getMesh()==cm&&node.getSurfaceGeometry()==surface&&surface.getMesh()==sm,"retained output identity");
  Baseline.need(Math.abs(area(cap)-4*expected)<1e-6,"advanced cap geometry");
  Baseline.need(node.getKineticCap()==state&&state.getTriangleCount()==cm.getTriangleCount()&&Math.abs(state.getCurrentOffset()-.2/Math.sqrt(14))<1e-7,"kinetic state advanced with output");
  var stats=node.getLastUpdateStats();Baseline.need(stats.fullBuilds==0&&stats.sourceTriangleTests==0,"event-free advance uses retained topology");
  Baseline.need(src.getMesh().getTriangleCount()==4,"borrowed source unchanged");
  System.out.println("API_CONSUMER_OK capAreaRatio=4 retainedMeshes=true noSourceEvent=true");
 }
}
