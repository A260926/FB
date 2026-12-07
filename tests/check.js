export function checks(suite) {
  const report={suite,tests:0,assertions:0,skipped:0,failures:[]};
  return {report,
    ok(condition,message='assertion') {report.assertions++;if(!condition) throw Error(message);},
    equal(actual,expected,message='equal') {this.ok(JSON.stringify(actual)===JSON.stringify(expected),`${message}: ${JSON.stringify(actual)} != ${JSON.stringify(expected)}`);},
    async test(name,fn) {report.tests++;try{await fn();}catch(e){report.failures.push({name,error:e.stack??String(e)});}},
    async finish() {document.body.append(Object.assign(document.createElement('pre'),{textContent:JSON.stringify(report,null,2)}));await fetch('/__result',{method:'POST',body:JSON.stringify(report)});}
  };
}
export function deferred() {let resolve;const promise=new Promise(r=>resolve=r);return {promise,resolve};}
export async function until(fn) {for(let i=0;i<100;i++){if(fn()) return;await new Promise(r=>setTimeout(r,10));}throw Error('ConditionTimeout');}
