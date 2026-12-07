export async function request(path,body) {
  const r=await fetch('/api/'+path,body===undefined?{}:{method:'POST',headers:{'content-type':'application/json'},body:JSON.stringify(body)});const value=await r.json();if(!r.ok)throw new Error(value.error);return value;
}
export async function mountRawEditor(root) {
  root.innerHTML='<label>原始 todo<textarea id="raw" spellcheck="false"></textarea></label><p><button id="save">保存</button> <button id="run">临时仓库试跑</button></p><pre id="status"></pre>';
  const input=root.querySelector('#raw'),status=root.querySelector('#status');input.value=(await request('session')).text;
  async function submit(action){try{await request('text',{text:input.value});status.textContent=JSON.stringify(await request(action,{}),null,2);}catch(e){status.textContent=e.message;}}
  root.querySelector('#save').onclick=()=>submit('save');root.querySelector('#run').onclick=()=>submit('run');
  return {input,status};
}
