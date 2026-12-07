package app

const indexHTML = `<!doctype html>
<html lang="zh">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>离线签名授权证书核验工作台</title>
<style>
 :root { --bg:#0f1115; --panel:#181b22; --ink:#e7e9ee; --muted:#9aa3b2; --ok:#3fb950; --bad:#f85149; --warn:#d29922; --line:#2a2f3a; }
 * { box-sizing:border-box; }
 body { margin:0; font:14px/1.45 -apple-system,BlinkMacSystemFont,"Segoe UI",Helvetica,Arial,sans-serif; background:var(--bg); color:var(--ink); }
 header { padding:16px 20px; border-bottom:1px solid var(--line); background:#12151b; position:sticky; top:0; z-index:2; }
 h1 { font-size:17px; margin:0 0 4px; font-weight:600; }
 .sub { color:var(--muted); font-size:12px; }
 main { padding:16px 20px; display:grid; gap:16px; max-width:1400px; }
 .panel { background:var(--panel); border:1px solid var(--line); border-radius:10px; padding:14px; }
 .panel h2 { font-size:14px; margin:0 0 10px; font-weight:600; letter-spacing:.02em; }
 .row { display:flex; flex-wrap:wrap; gap:10px; align-items:flex-end; }
 label { display:flex; flex-direction:column; gap:4px; font-size:12px; color:var(--muted); }
 input, select, button { font:inherit; color:var(--ink); background:#222733; border:1px solid var(--line); border-radius:6px; padding:6px 9px; }
 input[type=number] { width:110px; }
 button { cursor:pointer; }
 button.primary { background:#2d6cdf; border-color:#2d6cdf; }
 button:hover { filter:brightness(1.1); }
 .pill { display:inline-block; border-radius:999px; padding:1px 8px; font-size:11px; border:1px solid var(--line); }
 .pill.ok { color:var(--ok); border-color:var(--ok); }
 .pill.bad { color:var(--bad); border-color:var(--bad); }
 .pill.warn { color:var(--warn); border-color:var(--warn); }
 .pill.muted { color:var(--muted); }
 textarea { width:100%; min-height:180px; font:12px/1.4 ui-monospace,SFMono-Regular,Menlo,monospace; color:var(--ink); background:#0c0e12; border:1px solid var(--line); border-radius:8px; padding:10px; }
 .grid2 { display:grid; grid-template-columns:1fr 1fr; gap:16px; }
 @media (max-width:1000px){ .grid2{grid-template-columns:1fr;} }
 table { width:100%; border-collapse:collapse; font-size:12px; }
 th, td { text-align:left; padding:6px 8px; border-bottom:1px solid var(--line); vertical-align:top; }
 th { color:var(--muted); font-weight:500; }
 .mono { font-family:ui-monospace,SFMono-Regular,Menlo,monospace; }
 .muted { color:var(--muted); }
 .certrow.disabled { opacity:.55; }
 .toggle { cursor:pointer; text-decoration:underline dotted; }
 details summary { cursor:pointer; color:var(--muted); }
 .dag { font-family:ui-monospace,SFMono-Regular,Menlo,monospace; font-size:12px; }
 .dag .node { border-left:3px solid var(--line); padding:6px 10px; margin:6px 0; background:#0e1116; border-radius:0 6px 6px 0; }
 .dag .node.anchor { border-left-color:#58a6ff; }
 .dag .node.name { border-left-color:#bc8cff; }
 .dag .node.grant { border-left-color:var(--ok); }
 .dag .node .id { color:var(--muted); margin-right:8px; }
 .err { color:var(--bad); white-space:pre-wrap; }
 .hint { color:var(--muted); font-size:12px; margin-top:6px; }
 .kv { display:grid; grid-template-columns:auto 1fr; gap:2px 12px; font-size:12px; }
 .kv div:nth-child(odd){ color:var(--muted); }
 code { background:#0c0e12; padding:1px 5px; border-radius:4px; }
</style>
</head>
<body>
<header>
  <h1>离线签名授权证书核验工作台</h1>
  <div class="sub">有限自定义授权模型 · 人工测试密钥与合成证书 · 完全离线 · 不兼容完整 SPKI/SDSI 或真实企业权限系统</div>
</header>
<main>
  <section class="panel">
    <div class="row" style="justify-content:space-between">
      <div class="kv" id="meta"></div>
      <div class="row">
        <button id="reload">重新载入 /input</button>
        <button id="saveProject" class="primary">保存项目</button>
      </div>
    </div>
    <div class="hint">provenance：人工构造的公开合成输入 · 版本：<span id="version" class="mono">-</span></div>
  </section>

  <section class="panel">
    <h2>查询</h2>
    <div class="row">
      <label>身份 key <select id="qkey"></select></label>
      <label>action <select id="qaction"></select></label>
      <label>resource <select id="qresource"></select></label>
      <label>时刻 t <input id="qtime" type="number" min="0" value="100"></label>
      <label>requireDelegate <input id="qdelegate" type="checkbox"></label>
      <label>停用证书 IDs（逗号分隔） <input id="qdisabled" placeholder="n-a-ops"></label>
      <button id="runQuery" class="primary">运行查询</button>
      <button id="runResolve">名字解析</button>
    </div>
    <div id="queryResult" class="hint"></div>
  </section>

  <div class="grid2">
    <section class="panel">
      <h2>证书状态 <span class="pill muted" id="certCount">0</span></h2>
      <div class="hint">勾选复选框即临时停用该证书（不修改签名 body）。点击“查看签名”可检查原始字节签名。</span>
      <div style="max-height:520px;overflow:auto;margin-top:8px">
        <table><thead><tr><th>ID</th><th>kind</th><th>status</th><th>有效签名</th><th></th></tr></thead><tbody id="certTable"></tbody></table>
      </div>
    </section>
    <section class="panel">
      <h2>名字解析结果</h2>
      <div id="resolveResult" class="hint">运行“名字解析”查看 base/names 结果。</div>
      <h2 style="margin-top:14px">诊断（按证书 ID）</h2>
      <div id="diagList" class="hint"></div>
    </section>
  </div>

  <section class="panel">
    <h2>证明图 <span class="pill muted" id="proofSummary">-</span></h2>
    <div class="row" style="margin-bottom:8px">
      <button id="verifyProofBtn">核验当前证明</button>
      <span id="verifyResult" class="hint"></span>
    </div>
    <div id="proofDag" class="dag muted">允许结论时在此展示名字解析与授权 quorum 的 DAG 证明。</div>
  </section>

  <section class="panel">
    <h2>原始签名检查</h2>
    <div id="sigDetail" class="hint">点击证书表中的“查看签名”。</div>
  </section>

  <section class="panel">
    <h2>项目 JSON（完整可重开）</h2>
    <div class="row" style="margin-bottom:8px">
      <button id="dumpProject">载入到编辑器</button>
      <button id="importProject" class="primary">从编辑器导入</button>
      <span id="projectMsg" class="hint"></span>
    </div>
    <textarea id="projectEditor" spellcheck="false"></textarea>
  </section>
</main>
<script>
const $ = s => document.querySelector(s);
const state = { project:null, version:0, query:null, proof:null, disabled:new Set() };
const esc = s => String(s).replace(/[&<>"']/g, c => ({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;',"'":'&#39;'}[c]));
async function api(path, opts) {
  const r = await fetch(path, Object.assign({headers:{'Content-Type':'application/json'}}, opts||{}));
  let body = null; try { body = await r.json(); } catch(e) { body = {error:'non-JSON response'}; }
  if (!r.ok) throw Object.assign(new Error(body.error || ('HTTP '+r.status)), {status:r.status, body});
  return body;
}
function setMeta(p) {
  $('#meta').innerHTML =
    '<div>keys</div><div>'+p.keys.length+'</div>'+
    '<div>resources</div><div>'+p.resources.map(r=>esc(r.id)).join(', ')+'</div>'+
    '<div>actions</div><div>'+p.actions.map(esc).join(', ')+'</div>'+
    '<div>certificates</div><div>'+p.certificates.length+'</div>';
  $('#version').textContent = state.version;
}
function fillSelect(sel, values, current) {
  const el = $(sel); el.innerHTML = '';
  for (const v of values) { const o = document.createElement('option'); o.value=v; o.textContent=v; el.appendChild(o); }
  if (current != null && values.includes(current)) el.value = current;
}
function loadProjectState(p, ver) {
  state.project = p; state.version = ver; state.disabled = new Set(); state.proof = null;
  setMeta(p);
  fillSelect('#qkey', p.keys.map(k=>k.id), p.query && p.query.key);
  fillSelect('#qaction', p.actions, p.query && p.query.action);
  fillSelect('#qresource', p.resources.map(r=>r.id), p.query && p.query.resource);
  if (p.query) { $('#qtime').value = p.query.time; $('#qdelegate').checked = !!p.query.requireDelegate; }
  renderCertTable();
  $('#projectEditor').value = JSON.stringify(p, null, 2);
  $('#queryResult').textContent = '';
  $('#proofDag').innerHTML = '<span class="muted">允许结论时在此展示证明。</span>';
}
function renderCertTable() {
  const p = state.project; const tb = $('#certTable'); tb.innerHTML = '';
  $('#certCount').textContent = p.certificates.length;
  for (const c of p.certificates) {
    const tr = document.createElement('tr'); tr.className = 'certrow' + (state.disabled.has(c.id)?' disabled':'');
    const st = c._status || '—';
    const cls = st==='valid'?'ok':(st==='inactive'||st==='disabled'?'warn':'bad');
    tr.innerHTML = '<td class="mono">'+esc(c.id)+'</td><td>'+esc(c._kind||'?')+'</td>'+
      '<td><span class="pill '+cls+'">'+esc(st)+'</span></td>'+
      '<td class="mono">'+((c._validSigs||[]).map(esc).join(', ')||'<span class="muted">无</span>')+'</td>'+
      '<td><label style="flex-direction:row;gap:6px;align-items:center;color:var(--ink)"><input type="checkbox" data-dis="'+esc(c.id)+'" '+(state.disabled.has(c.id)?'checked':'')+'>停用</label> '+
      '<span class="toggle" data-sig="'+esc(c.id)+'">查看签名</span></td>';
    tb.appendChild(tr);
  }
  tb.querySelectorAll('[data-dis]').forEach(cb => cb.onchange = () => {
    cb.checked ? state.disabled.add(cb.dataset.dis) : state.disabled.delete(cb.dataset.dis);
    renderCertTable();
  });
  tb.querySelectorAll('[data-sig]').forEach(el => el.onclick = () => showSig(el.dataset.sig));
}
function showSig(id) {
  const c = state.project.certificates.find(x=>x.id===id); if (!c) return;
  let html = '<div class="mono">certificate '+esc(id)+'</div>';
  html += '<div class="hint">body 原始字节（base64，签名直接对该字节验证，不重新编码）：</div>';
  html += '<textarea readonly style="min-height:120px">'+esc(c.body)+'</textarea>';
  html += '<table style="margin-top:8px"><thead><tr><th>签名 key</th><th>状态</th><th>签名字节</th></tr></thead><tbody>';
  for (const s of c.signatures) {
    const ok = (c._validSigs||[]).includes(s.key);
    html += '<tr><td class="mono">'+esc(s.key)+'</td><td><span class="pill '+(ok?'ok':'bad')+'">'+(ok?'有效':'无效')+'</span></td><td class="mono">'+esc(s.signature.slice(0,24))+'…</span></td></tr>';
  }
  html += '</tbody></table>';
  html += '<div class="hint">解析出的 body：</div><div><code class="mono" style="white-space:pre-wrap">'+esc(c._bodyText||'')+'</code></div>';
  $('#sigDetail').innerHTML = html;
}
function disabledList() { return Array.from(state.disabled).sort(); }
async function runQuery() {
  $('#queryResult').textContent = '运行中…';
  const q = { key:$('#qkey').value, action:$('#qaction').value, resource:$('#qresource').value,
              time:Number($('#qtime').value||0), requireDelegate:$('#qdelegate').checked };
  const dis = $('#qdisabled').value.split(',').map(s=>s.trim()).filter(Boolean);
  const disabled = Array.from(new Set(dis.concat(disabledList()))).sort();
  if (disabled.length) q.disabled = disabled;
  state.query = q;
  try {
    const res = await api('/query', {method:'POST', body:JSON.stringify(q)});
    state.proof = res.proof;
    applyDiagnostics(res.diagnostics);
    const badge = res.allow ? '<span class="pill ok">allow</span>' : '<span class="pill bad">deny</span>';
    let msg = badge + ' 版本 '+res.version;
    if (res.allow) msg += ' · 最少证书集：'+res.proof.certificateIds.join(', ');
    else msg += ' · reason: '+esc(res.reason||'');
    $('#queryResult').innerHTML = msg;
    renderProof(res.proof);
  } catch(e) { $('#queryResult').innerHTML = '<span class="err">'+esc(e.message)+'</span>'; }
}
async function runResolve() {
  $('#resolveResult').textContent = '解析中…';
  const names = ($('#qnames')||{value:''}).value;
  try {
    const nm = (prompt('输入 base 与 names（空格分隔，例如 R team ops）：')||'').trim().split(/\s+/).filter(Boolean);
    if (!nm.length) { $('#resolveResult').textContent = '取消'; return; }
    const b = nm.shift();
    const req = { base:b, names:nm, time:Number($('#qtime').value||0) };
    const dis = disabledList(); if (dis.length) req.disabled = dis;
    const res = await api('/resolve', {method:'POST', body:JSON.stringify(req)});
    applyDiagnostics(res.diagnostics);
    $('#resolveResult').innerHTML = '<span class="pill '+(res.keys.length?'ok':'warn')+'">'+res.keys.length+' keys</span> '+
      (res.keys.length ? res.keys.map(k=>'<code>'+esc(k)+'</code>').join(' ') : '<span class="muted">（最小不动点为空）</span>');
  } catch(e) { $('#resolveResult').innerHTML = '<span class="err">'+esc(e.message)+'</span>'; }
}
function applyDiagnostics(diags) {
  const map = new Map(diags.map(d=>[d.id,d]));
  for (const c of state.project.certificates) {
    const d = map.get(c.id);
    if (d) { c._status = d.status; c._validSigs = d.validSignatures; }
  }
  renderCertTable();
  $('#diagList').innerHTML = '<table><thead><tr><th>ID</th><th>status</th><th>有效签名</th><th>无效签名提示</th></tr></thead><tbody>'+
    diags.map(d=>'<tr><td class="mono">'+esc(d.id)+'</td><td>'+esc(d.status)+'</td><td class="mono">'+
      (d.validSignatures.length?esc(d.validSignatures.join(', ')):'<span class="muted">无</span>')+
      '</td><td class="mono muted">'+esc((d.invalidSignatures||[]).join(', '))+'</td></tr>').join('')+'</tbody></table>';
}
function renderProof(proof) {
  if (!proof) { $('#proofDag').innerHTML = '<span class="muted">deny：无证明。</span>'; $('#proofSummary').textContent='deny'; return; }
  $('#proofSummary').textContent = proof.certificateIds.length+' 份证书 / '+proof.steps.length+' 步';
  const nodes = new Map(proof.steps.map(s=>[s.id,s]));
  const byId = new Map();
  for (const s of proof.steps) {
    const kind = s.kind;
    let claim = s.claim;
    let label = '';
    if (claim.type === 'cap') {
      label = 'cap('+claim.key+', '+claim.action+', '+claim.resource+', delegate='+claim.delegate+')';
    } else if (claim.type === 'name') {
      label = 'name('+claim.owner+' ▸ '+claim.name+' ▸ '+claim.key+')';
    }
    let html = '<div class="node '+kind+'"><span class="id">'+esc(s.id)+'</span>'+
      '<span class="pill muted">'+kind+'</span> '+
      (s.certificateId ? '<code>'+esc(s.certificateId)+'</code> ' : '<span class="muted">anchor</span> ')+
      '<div class="dag">'+esc(label)+'</div>';
    if (s.dependencies && s.dependencies.length) html += '<div class="muted">依赖：'+s.dependencies.map(esc).join(', ')+'</div>';
    if (s.quorum && s.quorum.length) {
      html += '<div class="pill ok" style="margin-top:4px">quorum（branch ▸ key）</div> '+
        s.quorum.map(p=>'<code>'+p.branch+' ▸ '+esc(p.key)+'</code>').join(' ');
    }
    html += '</div>';
    byId.set(s.id, html);
  }
  // Topological render: order already topological from server.
  $('#proofDag').innerHTML = proof.steps.map(s=>byId.get(s.id)).join('') +
    '<div class="hint">finalStep：<code>'+esc(proof.finalStep)+'</code> · certificateIds：'+
    proof.certificateIds.map(id=>'<code>'+esc(id)+'</code>').join(' ')+'</div>';
}
async function verifyProof() {
  if (!state.query || !state.proof) { $('#verifyResult').innerHTML='<span class="err">先运行一次允许的查询</span>'; return; }
  try {
    const res = await api('/verify-proof', {method:'POST', body:JSON.stringify({query:state.query, proof:state.proof})});
    $('#verifyResult').innerHTML = res.valid ? '<span class="pill ok">valid</span> 独立重放通过' : '<span class="pill bad">invalid</span> '+esc(res.reason||'');
  } catch(e) { $('#verifyResult').innerHTML = '<span class="err">'+esc(e.message)+'</span>'; }
}
async function loadInput() {
  try {
    const p = await api('/input');
    let ver = 1, proj = p;
    try { const v = await api('/project'); ver = v.version; proj = v.project; } catch(e) {}
    loadProjectState(proj, ver);
  } catch(e) { alert('载入失败：'+e.message); }
}
async function saveProject() {
  const txt = $('#projectEditor').value;
  let p;
  try { p = JSON.parse(txt); } catch(e) { $('#projectMsg').innerHTML='<span class="err">JSON 解析失败：'+esc(e.message)+'</span>'; return; }
  await saveRaw(txt);
}
async function saveRaw(txt) {
  try {
    const res = await api('/project', {method:'POST', body:txt});
    state.version = res.version; state.disabled = new Set(); state.proof = null;
    const v = await api('/project');
    state.project = v.project;
    loadProjectState(v.project, state.version);
    $('#projectMsg').innerHTML = '<span class="pill ok">已保存</span> 版本 '+state.version;
  } catch(e) { $('#projectMsg').innerHTML='<span class="err">'+esc(e.message)+'</span>'; }
}
$('#runQuery').onclick = runQuery;
$('#runResolve').onclick = runResolve;
$('#verifyProofBtn').onclick = verifyProof;
$('#reload').onclick = loadInput;
$('#saveProject').onclick = saveProject;
$('#dumpProject').onclick = () => { $('#projectEditor').value = JSON.stringify(state.project, null, 2); };
$('#importProject').onclick = async () => {
  const txt = $('#projectEditor').value;
  let p;
  try { p = JSON.parse(txt); } catch(e) { $('#projectMsg').innerHTML='<span class="err">JSON 解析失败：'+esc(e.message)+'</span>'; return; }
  await saveRaw(txt);
};
loadInput();
</script>
</body>
</html>`
