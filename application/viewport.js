// Application integration: camera behavior is delegated to the production library.
export function mountViewport(host, kind, drawing, affine = true) {
  host.replaceChildren();
  const stage = document.createElement('div'); stage.className = 'stage';
  host.append(stage);
  let owner, target, parent;
  if (kind === 'dom') {
    owner = document.createElement('div'); owner.className = 'dom-owner';
    target = document.createElement('div'); target.className = 'drawing';
    Object.assign(target.style, {width: drawing.width+'px', height: drawing.height+'px'});
    target.innerHTML = drawing.labels.map(l => `<span class="note" style="left:${l.x}px;top:${l.y}px">${l.text}</span>`).join('');
    for (const [id, [x,y]] of Object.entries(drawing.points)) {
      const p = document.createElement('i'); p.dataset.point = id;
      Object.assign(p.style,{position:'absolute',left:x+'px',top:y+'px',width:'0',height:'0'}); target.append(p);
    }
    parent = owner; owner.append(target); stage.append(owner);
    if (affine) owner.style.transform = 'matrix(1.08, .24, .31, .84, 24, 12)';
  } else {
    const ns = 'http://www.w3.org/2000/svg';
    owner = document.createElementNS(ns, 'svg'); owner.setAttribute('width',440); owner.setAttribute('height',300);
    if (affine) {owner.setAttribute('viewBox','-40 -30 900 500'); owner.setAttribute('preserveAspectRatio','xMidYMid meet');}
    parent = document.createElementNS(ns, 'g');
    if (affine) parent.setAttribute('transform','matrix(1 .2 .35 .8 40 25)');
    target = document.createElementNS(ns, 'g');
    target.innerHTML = `<rect width="${drawing.width}" height="${drawing.height}" fill="#e3effd" stroke="#37618c"/>` + drawing.labels.map(l => `<text x="${l.x}" y="${l.y}">${l.text}</text>`).join('');
    parent.append(target); owner.append(parent); stage.append(owner);
  }
  const initial = {viewBox: owner.getAttribute('viewBox'), parentTransform: parent.getAttribute('transform'), ownerTransform: owner.style.transform};
  const camera = window.panzoom(target, {affine, bounds:false, smoothScroll:false, minZoom:.05, maxZoom:8});
  return {
    host, stage, owner, target, parent, camera, kind, initial,
    screenPoint(id) {
      const [x,y] = drawing.points[id];
      if (kind === 'svg') {const p = new DOMPoint(x,y).matrixTransform(target.getScreenCTM()); return {x:p.x,y:p.y};}
      const r = target.querySelector(`[data-point="${id}"]`).getBoundingClientRect(); return {x:r.left,y:r.top};
    },
    rotateClient(x,y,angle) {const r = owner.getBoundingClientRect(); camera.rotateTo(x-r.left,y-r.top,angle);},
    zoomClient(x,y,scale) {const r = owner.getBoundingClientRect(); camera.zoomAbs(x-r.left,y-r.top,scale);},
    fit() {camera.showRectangle(drawing.fit);},
    dispose() {camera.dispose(); host.replaceChildren();}
  };
}
