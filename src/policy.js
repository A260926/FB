// The UI can reject a particular command once, before any mutation.
export class CommandPolicy {
  constructor(){this.blocks=new Set();}
  rejectNext(label,direction){this.blocks.add(`${label}:${direction}`);}
  check(label,direction){
    const key=`${label}:${direction}`;
    if(this.blocks.delete(key)) throw Error(`CommandBlocked ${key}`);
  }
}
