import {fixture,style,settle,key,pointer} from "../demo/menu-fixture.js";
export async function run(check) {
 const sheet=document.createElement('style');sheet.textContent=style;document.head.append(sheet);
 const {menu,host,node}=fixture('base',{hoverType:'on'});
 check(menu.elements.menuItems.length===2,'real Menubar built two top entries');
 check(host.querySelector('[role="menubar"]')!==null,'menubar role');
 pointer(node('file'),'pointerenter');await settle();
 check(menu.elements.submenuToggles[0].isOpen,'mouse preview opens File');
 const file=menu.elements.menuItems[0].elements.childMenu;
 key(node('file'),'ArrowDown');await settle();
 check(document.activeElement===node('export'),'real browser focuses Export');
 key(node('export'),'ArrowRight');await settle();
 check(node('export').getAttribute('aria-expanded')==='true','ArrowRight expands nested menu');
 check(document.activeElement===node('pdf'),'ArrowRight enters nested child');
 key(node('pdf'),'Escape');await settle();
 check(node('export').getAttribute('aria-expanded')==='false','Escape closes nested branch');
 check(document.activeElement===node('export'),'Escape restores parent link');
 key(node('export'),'Escape');await settle();
 check(document.activeElement===node('file'),'second Escape returns to top');
 check(node('file').getAttribute('aria-expanded')==='false','top branch now closed');
 check([...menu.dom.menu.children].filter(li=>li.querySelector('a').tabIndex===0).length===1,'single top roving tab stop');
 host.remove();sheet.remove();
 return 'CHECK_BASELINE: hover/nested/keyboard/aria verified';
}
