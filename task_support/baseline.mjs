import fs from 'node:fs';
import {createRequire} from 'node:module';
const require=createRequire(import.meta.url);
const {nj,ControlledLoader,render,renderString,gates}=require('./harness.cjs');
export const cases=[
  {name:'files-inheritance',async run(a) {
    const input=JSON.parse(fs.readFileSync('demo/input.json','utf8'));
    const env=new nj.Environment(new nj.FileSystemLoader('demo/views',{watch:false}),{autoescape:true});
    a.equal(env.render('page.njk',input),'<main>base:&lt;&amp;&gt;|<i>&lt;&amp;&gt;</i>\n</main>\n');
    a.equal(env.render('page.njk',{title:'Next'}),'<main>base:Next|<i>Next</i>\n</main>\n');
    a.equal(env.render('shell.njk',{title:'Solo'}),'<main>base:Solo</main>\n');
    const code=nj.compiler.compile('{% extends "shell.njk" %}{% block body %}C({{super()}}){% endblock %}',[],[],'compiled.njk',env.opts);
    const compiled=new nj.Template({type:'code',obj:new Function(code)()},env,'compiled.njk',true);
    a.equal(compiled.render({title:'Code'}),'<main>C(base:Code)</main>\n');
  }},
  {name:'async-order',async run(a) {
    const loader=new ControlledLoader({list:'{% asyncAll row in rows %}{{row | hold}}{% endall %}'});
    const gate=gates(),env=new nj.Environment(loader);env.addFilter('hold',gate.filter,true);
    const out=render(env,'list',{rows:['A','B']});a.deepEqual(gate.pending.map(x=>x.value),['A','B']);
    gate.release('B');a.equal(gate.pending.length,1);gate.release('A');a.equal(await out,'AB');
    a.equal(loader.calls.filter(x=>x==='list').length,1);
  }},
  {name:'async-include-and-cache',async run(a) {
    const loader=new ControlledLoader({root:'{% extends "layout" %}{% block body %}P({{super()}})|{% include "part" %}{% endblock %}',layout:'[{% block body %}base{% endblock %}]',part:'{{ title | hold }}'},['part']);
    const gate=gates(),env=new nj.Environment(loader);env.addFilter('hold',gate.filter,true);
    const out=render(env,'root',{title:'one'});a.deepEqual(loader.pending.map(x=>x.name),['part']);loader.release('part');a.equal(gate.pending[0].value,'one');gate.release('one');a.equal(await out,'[P(base)|one]');
    const out2=render(env,'root',{title:'two'});a.equal(loader.pending.length,0);gate.release('two');a.equal(await out2,'[P(base)|two]');a.equal(loader.calls.filter(x=>x==='part').length,1);
    a.equal(await renderString(env,'{% include "missing" ignore missing %}tail',{}),'tail');
  }}
];
