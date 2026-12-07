import CodeMirror from '../src/codemirror.js';
const mode=new URL(location.href).searchParams.get('mode')||'baseline';
const records=[],tests=[];let assertions=0;
function fail(msg){throw new Error(msg)}
const assert={ok(value,msg='expected truthy'){assertions++;if(!value)fail(msg)},equal(actual,expected,msg='not equal'){assertions++;if(actual!==expected)fail(msg+': '+JSON.stringify({actual,expected}))},deepEqual(actual,expected,msg='not deeply equal'){assertions++;if(JSON.stringify(actual)!==JSON.stringify(expected))fail(msg+': '+JSON.stringify({actual,expected}))}};
const fixture={value:'left aa right\nmiddle bb end\nlast cc done',ranges:[{anchor:{line:0,ch:5},head:{line:0,ch:7}},{anchor:{line:1,ch:9},head:{line:1,ch:7}},{anchor:{line:2,ch:5},head:{line:2,ch:7}}],primary:1,candidates:['zhong','中','中文'],final:'中文'};
function createEditor(value=fixture.value,ranges=fixture.ranges,primary=fixture.primary){const host=document.createElement('div');document.body.append(host);const cm=CodeMirror(host,{value,inputStyle:'textarea',cursorBlinkRate:0,viewportMargin:Infinity});cm.focus();cm.setSelections(ranges,primary);cm.clearHistory();return cm}
function sendComposition(cm,type,data=''){const event=new Event(type,{bubbles:true});Object.defineProperty(event,'data',{value:data});cm.getInputField().dispatchEvent(event)}
function sendInput(cm,value,inputType='insertCompositionText'){const el=cm.getInputField();el.value=value;el.setSelectionRange(value.length,value.length);el.dispatchEvent(new InputEvent('input',{data:value,inputType,isComposing:!!cm.display.input.composing,bubbles:true}))}
const suite={test(group,name,run){if(typeof run!=='function')fail('test needs function');tests.push({group,name,run})},assert,CodeMirror,fixture,createEditor,sendComposition,sendInput};
try{
 const module=await import(mode==='target'?'../test/ime-multicursor.mjs':'./baseline.mjs');
 if(typeof module.register!=='function')fail('module must export register(suite)');
 await module.register(suite);
 if(!tests.length)fail('no registered tests');
 for(const t of tests){const before=assertions;await t.run();if(assertions===before)fail('case has no assertions: '+t.name);records.push({group:t.group,name:t.name,assertions:assertions-before})}
 const required=mode==='target'?['atomic-gate','composition-spans','history']:['ordinary-input','composition-path','history','beforechange-path'];
 for(const group of required)if(!records.some(t=>t.group===group))fail('missing group '+group);
 const result={phase:'complete',mode,passed:records.length,assertions,records,markers:mode==='target'?['CM_ATOMIC_GATE_OK','CM_COMPOSITION_SPANS_OK','CM_ATOMIC_HISTORY_OK']:['CM_ORDINARY_MULTICURSOR_OK','CM_COMPOSITION_PATH_OK','CM_HISTORY_OK','CM_FILTER_CHANGE_OK']};
 document.querySelector('#report').textContent=JSON.stringify(result,null,2);document.body.dataset.taskResult=btoa(unescape(encodeURIComponent(JSON.stringify(result))));
}catch(error){const result={phase:'failed',mode,error:String(error.stack||error),records,assertions};document.querySelector('#report').textContent=JSON.stringify(result,null,2);document.body.dataset.taskResult=btoa(unescape(encodeURIComponent(JSON.stringify(result))))}
