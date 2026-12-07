import fs from 'node:fs';
const rows=JSON.parse(fs.readFileSync('output/calendar-inbox.json','utf8'));
if(!Array.isArray(rows)||rows.length!==2)throw Error('example must produce two current events');
const master=rows.find(x=>x.uid==='design@example.test'&&x.recurrenceId==='');
const instance=rows.find(x=>x.uid==='design@example.test'&&x.recurrenceId==='20270311T090000Z');
if(!master||!instance||master.sequence!==2||master.stamp!=='2027-03-01T10:00:00Z'||master.summary!=='Design, review'||master.start!=='2027-03-10T09:00:00Z'||master.end!=='2027-03-10T10:00:00Z'||master.attendees?.find(x=>x.address==='mailto:ada@example.test')?.partstat!=='ACCEPTED'||instance.start!=='2027-03-11T11:00:00Z'||instance.attendees?.[0]?.partstat!=='NEEDS-ACTION')throw Error('example content mismatch');
console.log('CALENDAR_INBOX_EXAMPLE_OK events=2 reply=ACCEPTED');
