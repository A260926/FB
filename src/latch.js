export function latch(){let release,enter;const entered=new Promise(r=>enter=r),gate=new Promise(r=>release=r);return {entered,wait(){enter();return gate;},release};}
