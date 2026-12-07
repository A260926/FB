import {compile,serialize,stringify} from '../index.js';
const inputs=['.card{color:red;&{color:blue;}color:green;}', '.card{color:red;@media (min-width:1px){color:blue;}color:green;}'];
for (const input of inputs) console.log(JSON.stringify({input,output:serialize(compile(input),stringify)}));
