package ln
import("testing";"math";"fmt")
func TestBaseline(t *testing.T){
 ts:=[]*Triangle{NewTriangle(Vector{0,0,0},Vector{1,0,0},Vector{1,1,0}),NewTriangle(Vector{0,0,0},Vector{1,1,0},Vector{0,1,0})}
 m:=NewMesh(ts);m.Compile();h:=m.Intersect(Ray{Vector{0.75,0.25,2},Vector{0,0,-1}})
 if h.Shape!=ts[0]||math.Abs(h.T-2)>1e-12{t.Fatalf("triangle hit: %+v",h)}
 if len(m.Paths())!=6{t.Fatal("triangle edges lost")}
 s:=&Scene{};s.Add(m)
 paths:=s.Render(Vector{0.5,0.5,3},Vector{0.5,0.5,0},Vector{0,1,0},256,256,60,0.1,10,0.05)
 if len(paths)<4{t.Fatalf("rendered paths=%d",len(paths))}
 points:=0;for _,p:=range paths{for _,v:=range p{if math.IsNaN(v.X)||math.IsNaN(v.Y)||math.IsInf(v.X,0)||math.IsInf(v.Y,0)||v.X<0||v.X>256||v.Y<0||v.Y>256{t.Fatalf("invalid projected vertex: %+v",v)};points++}}
 if points<12{t.Fatal("render did not produce geometry")}
 fmt.Printf("BASELINE_RENDER_OK paths=%d points=%d hit_t=%.3f\n",len(paths),points,h.T)
}
