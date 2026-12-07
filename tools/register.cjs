const fs=require('node:fs');
const path=require('node:path');
const {transform}=require('../vendor/node_modules/sucrase');
const original=require.extensions['.js'];
const root=path.resolve(__dirname,'../source')+path.sep;
require.extensions['.js']=(module,filename)=>{
  if(!filename.startsWith(root)) return original(module,filename);
  module._compile(transform(fs.readFileSync(filename,'utf8'),
    {transforms:['flow','jsx','imports'],filePath:filename}).code,filename);
};
// Production modules resolve their packaged external dependencies from vendor.
const Module=require('node:module');
const resolve=Module._resolveFilename;
Module._resolveFilename=function(request,parent,...args){
  if(parent && parent.filename.startsWith(root) && !request.startsWith('.') && !request.startsWith('/') && !request.startsWith('node:')) {
    return resolve.call(this,request,{...parent,paths:[path.resolve(__dirname,'../vendor/node_modules'),...parent.paths]},...args);
  }
  return resolve.call(this,request,parent,...args);
};
