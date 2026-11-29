use euc::{Buffer2d, Pipeline, TriangleList, DepthMode, Texture};
use std::sync::atomic::{AtomicUsize,Ordering};
struct Flat { value:f32, calls: AtomicUsize }
impl<'r> Pipeline<'r> for Flat {
 type Vertex=[f32;4]; type VertexData=f32; type Primitives=TriangleList;
 type Fragment=f32; type Pixel=f32;
 fn depth_mode(&self)->DepthMode { DepthMode::LESS_WRITE }
 fn vertex(&self,v:&Self::Vertex)->([f32;4],f32){(*v,self.value)}
 fn fragment(&self,v:f32)->f32{self.calls.fetch_add(1,Ordering::Relaxed);v}
 fn blend(&self,_:f32,v:f32)->f32{v}
}
fn main(){
 let mut color=Buffer2d::fill([256,256],0.0f32); let mut depth=Buffer2d::fill([256,256],1.0f32);
 let tri=[[-0.8,-0.8,0.3,1.0],[0.8,-0.8,0.3,1.0],[0.0,0.8,0.3,1.0]];
 let front=Flat{value:0.75,calls:AtomicUsize::new(0)};
 front.render(&tri,&mut color,&mut depth);
 let c=color.read([128,128]);let z=depth.read([128,128]);
 assert!((c-0.75).abs()<1e-5,"center color={c}");assert!((z-0.3).abs()<1e-5,"depth={z}");
 let covered=color.raw().iter().filter(|&&v|v>0.7).count();assert!(covered>500&&covered<65536);
 let back=Flat{value:0.25,calls:AtomicUsize::new(0)};
 let far=tri.map(|mut v|{v[2]=0.7;v});back.render(&far,&mut color,&mut depth);
 assert_eq!(back.calls.load(Ordering::Relaxed),0);assert_eq!(color.read([128,128]),c);assert_eq!(depth.read([128,128]),z);
 assert_eq!(color.read([0,0]),0.0);assert!(front.calls.load(Ordering::Relaxed)>100);
 println!("BASELINE_OK euc color={c:.2} depth={z:.2} covered={covered} calls={}",front.calls.load(Ordering::Relaxed));
}
