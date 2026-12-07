export function parseDeepLink(text) {
  const u=new URL(text);
  if(u.protocol!=='deskdoc:'||u.hostname!=='open'||u.username||u.password||u.port||u.hash)throw Error('Invalid deep link');
  const parts=u.pathname.split('/').slice(1).map(decodeURIComponent);
  if(parts.length!==2||parts.some(x=>!x||x.includes('/')))throw Error('Expected workspace/document');
  for(const key of u.searchParams.keys())if(key!=='anchor')throw Error('Unknown link option');
  if(u.searchParams.getAll('anchor').length>1)throw Error('Duplicate anchor');
  return {workspace:parts[0],doc:parts[1],anchor:u.searchParams.get('anchor')||''};
}
