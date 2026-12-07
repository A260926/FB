import React,{useState} from 'react';
import {createRoot} from 'react-dom/client';
import {createPortal} from 'react-dom';
import WindowScroller from '../source/WindowScroller/WindowScroller';
import List from '../source/List/List';
const hosts={a:document.getElementById('host-a'),b:document.getElementById('host-b'),page:window};
const portalFor=h=>h===window?document.getElementById('page-list'):(h||document.getElementById('detached'));
function Panel({name,host,interval}){
 return <WindowScroller scrollElement={host} scrollingResetTimeInterval={interval} serverHeight={120} serverWidth={320}>
  {({height,width,scrollTop,scrollLeft,isScrolling,onChildScroll,registerChild})=><section>
   <strong>{name}</strong><pre>{JSON.stringify({height,width,scrollTop,scrollLeft,isScrolling,interval})}</pre>
   {createPortal(<div ref={registerChild} data-panel={name}>
    <List autoHeight height={height} width={Math.max(width-6,1)} scrollTop={scrollTop} isScrolling={isScrolling}
      onScroll={onChildScroll} rowCount={60} rowHeight={28}
      rowRenderer={({index,key,style})=><div className="row" key={key} style={style}>{name} row {index}</div>}/>
   </div>,portalFor(host))}
  </section>}
 </WindowScroller>;
}
function App(){
 const [where,setWhere]=useState('a');const [show,setShow]=useState(true);
 return <><p>第一个订阅：<button onClick={()=>setWhere('a')}>A</button><button onClick={()=>setWhere('none')}>null</button><button onClick={()=>setWhere('b')}>B</button><button onClick={()=>setShow(v=>!v)}>挂载/卸载</button></p>
  {show&&<Panel name="moving" host={hosts[where]||null} interval={100}/>}
  <Panel name="shared-A" host={hosts.a} interval={180}/>
  <Panel name="independent-B" host={hosts.b} interval={400}/>
  <Panel name="page" host={window} interval={120}/>
 </>;
}
createRoot(document.getElementById('app')).render(<App/>);
