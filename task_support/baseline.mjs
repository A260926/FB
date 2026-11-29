import assert from 'node:assert/strict';
import {registerHooks} from 'node:module';
import {readFileSync,existsSync} from 'node:fs';
import {runInThisContext} from 'node:vm';
const root = new URL('../',import.meta.url);
runInThisContext(readFileSync(new URL('external/gl-matrix.js',root),'utf8'));
registerHooks({
    resolve(s, ctx, next) {
        if(s.startsWith('.') && ctx.parentURL && !s.endsWith('.ts') && !s.endsWith('.js')) {
            const u=new URL(s+'.ts',ctx.parentURL);
            if (u.href.startsWith(root.href) && existsSync(u)) return next(u.href,ctx);
        }
        return next(s,ctx);
    }
});
const {FBO}=await import('../src/fbo.ts');
const gl={context_id:9,FRAMEBUFFER:1,FRAMEBUFFER_BINDING:2,
    bound:'screen',viewport_data:new Float32Array([3,4,10,12]),
    getParameter(){return this.bound},bindFramebuffer(t, v){this.bound=v},
    viewport(...v){this.viewport_data.set(v)},setViewport(v){this.viewport_data.set(v)}};
globalThis.gl=gl;
function target(name,w,h) {
    const o=new FBO(null,null,false,gl);
    o.handler=name;o.width=w;o.height=h;o.color_textures=[{}];
    return o;
}
const a=target('outer',8,6),b=target('inner',4,3);
a.bind(true); b.bind(true); b.unbind();
assert.equal(gl.bound,'outer');
assert.deepEqual([...gl.viewport_data],[0,0,8,6]);
assert.equal(FBO.current,null);
a.unbind();
assert.equal(gl.bound,'screen');
console.log('BASELINE nested-binding-restored=1 active-pass-restored=0');
