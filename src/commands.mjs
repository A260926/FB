export function bindCommands(toolbar, content, commands) {
  const listeners=[];
  for(const [name,run] of Object.entries(commands)) {
    const button=toolbar.ownerDocument.createElement('button');button.type='button';button.textContent=name;button.dataset.command=name;
    const down=e=>e.preventDefault(); const click=()=>{content.focus();run();};
    button.addEventListener('pointerdown',down);button.addEventListener('click',click);toolbar.append(button);
    listeners.push(()=>{button.removeEventListener('pointerdown',down);button.removeEventListener('click',click);});
  }
  return ()=>listeners.forEach(fn=>fn());
}
