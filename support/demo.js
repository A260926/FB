const {Sortable,Sensors}=appRequire('/src/index.js');
const demo=document.getElementById('demo');
demo.innerHTML='<h2>可操作列表</h2><div style="display:flex;gap:30px"><ul><li class="item"><button class="handle">标题</button></li><li class="item"><button class="handle">正文</button></li></ul><ul><li class="item"><button class="handle">图片</button></li></ul><ul></ul></div>';
const options={draggable:'.item',handle:'.handle',delay:0};
if(Sensors.KeyboardSensor)options.sensors=[Sensors.KeyboardSensor];
const manual=new Sortable([...demo.querySelectorAll('ul')],options);
for(const type of ['sortable:start','sortable:sorted','sortable:stop'])manual.on(type,e=>{document.getElementById('actions').textContent+=type+' '+(e.newIndex??e.startIndex??'')+'\n';});
