import '../dist/shoelace.js';
import {expect,fixture,html,waitUntil} from '@open-wc/testing';
describe('fixed sync production consumer',()=>{it('uses a real shared content key',async()=>{
 const box=await fixture(html`<div><sl-carousel style="width:300px"><sl-carousel-item slide-key="A">A</sl-carousel-item><sl-carousel-item slide-key="B">B</sl-carousel-item></sl-carousel><sl-carousel style="width:300px"><sl-carousel-item slide-key="B">B</sl-carousel-item><sl-carousel-item slide-key="A">A</sl-carousel-item></sl-carousel></div>`);
 const [a,b]=box.querySelectorAll('sl-carousel');expect('syncGroup' in a).to.equal(true);a.syncGroup='fixed-consumer';b.syncGroup='fixed-consumer';await Promise.all([a.updateComplete,b.updateComplete]);await waitUntil(()=>b.activeSlide===1);a.goToSlide(1,'auto');await waitUntil(()=>b.activeSlide===0);expect(b.getSlides()[b.activeSlide].getAttribute('slide-key')).to.equal('B');
});});
