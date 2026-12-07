// A production API consumer, independent of the contributed test file.
export async function consume(api,{check,until,host}) {
  check(typeof api.createStyleScope==='function','public createStyleScope export');
  const a=api.createStyleScope(), b=api.createStyleScope(), c=api.createStyleScope();
  const spec=id=>({id:'/'+id+'.css',href:'/fixtures/'+id+'.css'});
  a.replace([spec('base'),spec('theme')]);
  b.replace([spec('theme'),spec('accent')]);
  const links=()=>[...document.querySelectorAll('link[rel=stylesheet]')].filter(n=>n.href.includes('/fixtures/'));
  check(links().length===3,'one node per shared ID');
  const old=links().slice(), oldHrefs=old.map(n=>n.href);
  let failed=false;try{c.replace([spec('accent'),spec('base')]);}catch{failed=true;}
  check(failed,'cycle must reject');
  check(links().every((n,i)=>n===old[i]&&n.href===oldHrefs[i]),'cycle has no DOM side effects');
  a.dispose();check(links().length===2,'shared theme survives one owner');
  b.dispose();c.dispose();check(links().length===0,'last owner removes styles');
}
