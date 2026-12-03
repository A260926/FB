import assert from 'node:assert/strict';
import React from 'react';
import TestRenderer,{act} from 'react-test-renderer';
import {useForm} from '../src/useForm.ts';
import {useController} from '../src/useController.ts';
import fs from 'node:fs';
import path from 'node:path';
(globalThis as any).IS_REACT_ACT_ENVIRONMENT=true;
let form:any,controller:any;
function Harness(){
 form=useForm({defaultValues:{date:'2020-01-02'}});
 controller=useController({name:'date',control:form.control});
 void controller.fieldState.isDirty;void controller.fieldState.isTouched;
 return null;
}
let tree:any;
try{
 await act(async()=>{tree=TestRenderer.create(React.createElement(Harness));});
 assert.equal(controller.field.value,'2020-01-02');
 await act(async()=>{controller.field.onChange('2021-02-03');});
 assert.equal(form.getValues('date'),'2021-02-03');
 assert.equal(controller.field.value,'2021-02-03');
 await act(async()=>{controller.field.onBlur();});
 assert.equal(form.getFieldState('date').isTouched,true);
 console.log('RHF_CONTROLLED_VALUE_OK');
 await act(async()=>{form.reset({date:'2030-03-04'});});
 assert.equal(form.getValues('date'),'2030-03-04');
 assert.equal(controller.field.value,'2030-03-04');
 assert.equal(form.getFieldState('date').isTouched,false);
 console.log('RHF_RESET_OK');
 const indexSource=fs.readFileSync(path.resolve(import.meta.dirname,'../src/index.ts'),'utf8');
 assert.equal(/useCompositeController/.test(indexSource),false);
 assert.equal('draftStatus' in form.getFieldState('date'),false);
 console.log('RHF_COMPOSITE_GAP_CONFIRMED');
}finally{if(tree)await act(async()=>{tree.unmount();});}
