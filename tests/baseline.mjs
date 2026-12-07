import {createRange} from '../examples/workbench.mjs';
export async function run(check){
 check(Intl.DateTimeFormat().resolvedOptions().timeZone==='America/New_York','explicit NY browser timezone');
 let changes=0;const r=createRange({showMonths:2,onChange:()=>changes++,defaultDate:[new Date('2024-11-02T05:30:00Z'),new Date('2024-11-02T06:30:00Z')]});
 const {fp,first,second}=r;
 check(fp.selectedDates.length===2,'rangePlugin retains two endpoints');
 check(first.value==='2024-11-02 01:30','first input wall time');
 check(second.value==='2024-11-02 02:30','second input wall time');
 check(fp.calendarContainer.isConnected,'real calendar DOM connected');
 check(fp.daysContainer.querySelectorAll('.dayContainer').length===2,'two real month panels');
 check(fp.daysContainer.querySelectorAll('.selected').length>0,'selected days rendered');
 fp.setDate([new Date('2024-11-03T05:30:00Z'),new Date('2024-11-03T06:30:00Z')],true);
 check(changes===1,'setDate emits one change');
 check(first.value===second.value&&first.value==='2024-11-03 01:30','two different instants share wall label');
 check(fp.selectedDates[1]-fp.selectedDates[0]===0,'baseline witness: existing time sync collapses later fold instant');
 second.focus();check(fp.latestSelectedDateObj===fp.selectedDates[1],'second focus selects endpoint identity');
 check(fp.hourElement.value==='01'&&fp.minuteElement.value==='30','time controls follow focused endpoint');
 fp.setDate(['2024-11-04 10:00','2024-11-04 11:00'],true);
 check(first.value==='2024-11-04 10:00'&&second.value==='2024-11-04 11:00','ordinary range remains usable');
 fp.destroy();check(!r.root.querySelector('.flatpickr-calendar'),'destroy removes calendar');r.root.remove();
}
