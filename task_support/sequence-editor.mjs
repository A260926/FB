import {copyFileSync} from 'node:fs';
if(!process.env.WORKBENCH_TODO || !process.argv[2]) throw new Error('missing sequence editor input');
copyFileSync(process.env.WORKBENCH_TODO,process.argv[2]);
