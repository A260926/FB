import {registerHooks} from 'node:module';
import {readFileSync} from 'node:fs';
const base=new URL('../',import.meta.url);
registerHooks({
    resolve(spec,ctx,next) {
        if(spec==='three') return next(new URL('vendor/three/build/three.module.js',base).href,ctx);
        if(spec.startsWith('.') && spec.endsWith('.generated.js')){
            return {shortCircuit:true,url:new URL(spec,ctx.parentURL).href};
        }
        return next(spec,ctx);
    },
    load(url,ctx,next) {
        if(!url.endsWith('.generated.js'))return next(url,ctx);
        const indirect=url.endsWith('_indirect.generated.js');
        const source=readFileSync(new URL(url.replace(/(?:_indirect)?\.generated\.js$/,'.template.js')),'utf8');
        const state=[];
        const lines=[];
        for(const line of source.split('\n')) {
            if (/^\s*\/\* @if INDIRECT \*\/\s*$/.test(line))state.push(indirect);
            else if (/^\s*\/\* @else \*\/\s*$/.test(line))state[state.length-1]=!state.at(-1);
            else if (/^\s*\/\* @endif \*\/\s*$/.test(line))state.pop();
            else if (state.every(Boolean))
                lines.push(line.replace(/\/\* @echo INDIRECT_STRING \*\//g,indirect?'_indirect':'')
                    .replace(/\/\* @echo VERSION \*\//g,'0.9.18-local'));
        }
        if(state.length)throw Error('unclosed template block');
        return {format:'module',source:lines.join('\n'),shortCircuit:true};
    }
});
