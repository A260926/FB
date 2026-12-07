import {scene,tick,ThemeSample} from './fixtures.mjs';
export const cases={async baseline(check){
 const s=scene({veilBackground:'transparent'});await tick();
 check(s.sample.dark===true,'static composed background across assignedSlot and host');
 check(s.sample.hasAttribute('dark'),'Reactive render reflects dark');
 check(getComputedStyle(s.sample.shadowRoot.querySelector('.sample')).color==='rgb(0, 128, 0)','custom property inherited through shadow root, global selector isolated');
 check(s.sample.assignedSlot===s.root.querySelector('slot[name=a]'),'real browser slot assignment');
 s.sample.detectDarkMode='off';s.sample.dark=false;await tick();
 check(!s.sample.hasAttribute('dark'),'manual mode reflects light');
 const other=new ThemeSample();other.style.background='white';document.body.append(other);await tick();
 check(other.dark===false,'independent real component on white');
 other.remove();s.cleanup();
}};
