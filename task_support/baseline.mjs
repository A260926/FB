export default async function({check,env}){
 const {Flickity,document,box}=env;
 const host=box(document.createElement('div'),400);document.body.append(host);
 const elems=[100,130,160,110].map(w=>box(document.createElement('div'),w,80));host.append(...elems);
 const f=new Flickity(host,{percentPosition:false,groupCells:true,resize:false});
 check.equal(f.cells.length,4);check.equal(f.slides.length,2);check.equal(f.slideableWidth,500);check.equal(f.pageDots.dots.length,2);
 console.log('normal cells=4 slides=2 track=500 dots=2');
 box(host,250);f.resize();
 check.equal(f.size.innerWidth,250);check.equal(f.slides.length,3);check.equal(f.pageDots.dots.length,3);
 console.log('idle resize viewport=250 slides=3 dots=3');
 f.isAnimating=true;f.velocity=7;box(host,200);f.resize();
 check.equal(f.size.innerWidth,250);check.equal(f.velocity,7);
 console.log('existing moving-resize ignored viewport=250 requested=200 velocity=7');
 f.isAnimating=false;f.destroy();check.equal(host.flickityGUID,undefined);
 console.log('BASELINE_OK');
}
