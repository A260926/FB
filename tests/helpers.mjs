export function check(ok,message){if(!ok)throw Error(message);}
export function equal(actual,expected,message){check(JSON.stringify(actual)===JSON.stringify(expected),message+': '+JSON.stringify({actual,expected}));}
export const el=id=>document.getElementById(id);
export function deepActive(root=document){const a=root.activeElement;return a?.shadowRoot?deepActive(a.shadowRoot)||a:a;}
