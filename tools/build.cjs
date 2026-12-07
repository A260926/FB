const fs=require('node:fs');
const path=require('node:path');
const esbuild=require('../vendor/node_modules/esbuild-wasm');
const {transform}=require('../vendor/node_modules/sucrase');
async function build(){
  await esbuild.build({absWorkingDir:path.resolve(__dirname,'..'),entryPoints:['demo/app.jsx'],
    outfile:'.demo-build/bundle.js',bundle:true,platform:'browser',format:'iife',
    nodePaths:[path.resolve(__dirname,'../vendor/node_modules')],
    define:{'process.env.NODE_ENV':'"production"'},logLevel:'silent',
    plugins:[{name:'upstream-flow',setup(build){build.onLoad({filter:/\.js$/},async args=>{
      if(!args.path.includes(path.sep+'source'+path.sep)) return;
      return {contents:transform(fs.readFileSync(args.path,'utf8'),{transforms:['flow','jsx'],filePath:args.path}).code,loader:'js'};
    });}}]});
  console.log('OBS offline browser bundle built from unchanged production modules');
}
module.exports=build;
if(require.main===module) build().then(()=>esbuild.stop()).catch(e=>{console.error(e);esbuild.stop();process.exitCode=1;});
