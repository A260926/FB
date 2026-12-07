export default async function({Swup,check,fixture}){
const swup=new Swup({animationSelector:false,animateHistoryBrowsing:true});await fixture.frame();
check(history.state.source==='swup'&&history.state.business==='preserve','history initialization preserves application state');
check(history.scrollRestoration==='manual','real browser history set to manual');
const original=document.querySelector('#swup');
window.scrollTo(90,800);fixture.scope('left').scrollTo(210,310);fixture.scope('right').scrollTo(180,450);await fixture.frame();
check(window.scrollY===800&&window.scrollX===90,'native window two-axis scrolling');
check(fixture.scope('left').scrollLeft===210&&fixture.scope('right').scrollTop===450,'independent native scroller positions');
let rendered=false;const off=swup.hooks.on('page:view',()=>rendered=true);document.querySelector('a[href="/b"]').click();await fixture.until(()=>rendered,'delegated link render');off();
check(document.title==='Reading B'&&location.pathname==='/b','production delegated click fetches and renders B');
check(document.querySelector('#swup')!==original&&swup.cache.has('/b'),'production replacement and HTML cache');
const bIndex=history.state.index;
check(window.scrollY===0,'existing fresh-navigation reset');
rendered=false;const off2=swup.hooks.on('page:view',()=>rendered=true);history.back();await fixture.until(()=>rendered,'native POP render');off2();await fixture.frame();
check(location.pathname==='/a'&&document.title==='Reading A'&&history.state.index===bIndex-1,'native history POP renders previous entry');
check(document.querySelector('#swup').textContent.includes('Left a'),'production parser replaces destination scopes');
fixture.scope('left').scrollTop=2500;await fixture.frame();
check(fixture.scope('left').scrollTop===fixture.scope('left').scrollHeight-fixture.scope('left').clientHeight&&fixture.scope('left').scrollTop<2500,'browser clamps unavailable scope capacity');
fixture.resizeContent(6000);await fixture.frame();window.scrollTo(0,4200);await fixture.frame();
check(window.scrollY===4200,'delayed layout creates real scroll capacity');
await swup.destroy();check(!swup.cache.has('/a')&&!swup.cache.has('/b'),'destroy clears cached page entries');
}
