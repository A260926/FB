export function showPreview(api, host) {
  api.style('/fixtures/base.css', '/base.css');
  api.style('/fixtures/theme.css', '/theme.css');
  const p = document.createElement('p');
  p.className = 'sample'; p.textContent = '活动视图的样式预览'; host.append(p);
  return p;
}
