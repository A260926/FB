export function createTextResource(text,theme) {
  const node=document.createElement('pre');
  node.textContent=`${theme}: ${text}`;
  return {node,dispose(){node.remove()}};
}
export async function renderRemote(text,theme,{signal}) {
  const url=new URL('/api/render',globalThis.location.origin);
  url.searchParams.set('text',text);url.searchParams.set('theme',theme);
  const response=await fetch(url,{signal});
  if(!response.ok) throw new Error(`preview HTTP ${response.status}`);
  const value=await response.json();
  const blob=new Blob([value.text],{type:'text/plain'});
  const objectURL=URL.createObjectURL(blob);
  const node=document.createElement('section');
  const pre=document.createElement('pre');pre.textContent=value.text;node.append(pre);
  const link=document.createElement('a');link.href=objectURL;link.download='preview.txt';link.textContent='下载这份预览';node.append(link);
  let disposed=false;
  return {node,dispose(){if(!disposed){disposed=true;URL.revokeObjectURL(objectURL);node.remove()}}};
}
