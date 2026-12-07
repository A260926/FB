'use strict';
const {PassThrough,Writable}=require('node:stream');
const blessed=require('../');
exports.createScreen=function(cols=30,rows=12){
 const input=new PassThrough();input.isTTY=true;input.setRawMode=()=>{};
 const chunks=[];const output=new Writable({write(data,enc,cb){chunks.push(Buffer.from(data));cb();}});
 output.isTTY=true;output.columns=cols;output.rows=rows;
 const screen=blessed.screen({input,output,terminal:'xterm',smartCSR:false,autoPadding:true,fullUnicode:false,warnings:false});
 return {screen,input,output,chunks,resize(w,h){output.columns=w;output.rows=h;screen.program.cols=w;screen.program.rows=h;screen.program.emit('resize');},close(){screen.destroy();input.destroy();output.destroy();}};
};
exports.cells=s=>s.lines.map(row=>row.map(cell=>cell[1]).join(''));
exports.mouse=(s,x,y,action='mousedown')=>s.program.emit('mouse',{x,y,action,button:'left'});
