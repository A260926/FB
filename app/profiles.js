(function(root){
const z=n=>String(n).padStart(2,'0');
const make=(id,us,months,days,short,firstDay,isRTL=false)=>({id,firstDay,isRTL,ariaLabel:id+' calendar',
 i18n:{previousMonth:id==='en-US'?'Previous Month':'Mois précédent',nextMonth:id==='en-US'?'Next Month':'Mois suivant',months,weekdays:days,weekdaysShort:short},
 parse(text){const m=/^(\d{2})\/(\d{2})\/(\d{4})$/.exec(text);if(!m)return null;const day=+m[us?2:1],month=+m[us?1:2],year=+m[3];const d=new Date(year,month-1,day);return d.getFullYear()===year&&d.getMonth()===month-1&&d.getDate()===day?d:null;},
 toString(d){return us?z(d.getMonth()+1)+'/'+z(d.getDate())+'/'+d.getFullYear():z(d.getDate())+'/'+z(d.getMonth()+1)+'/'+d.getFullYear();}
});
root.Profiles={en:make('en-US',true,'January February March April May June July August September October November December'.split(' '),'Sunday Monday Tuesday Wednesday Thursday Friday Saturday'.split(' '),'Sun Mon Tue Wed Thu Fri Sat'.split(' '),0),fr:make('fr-FR',false,'Janvier Février Mars Avril Mai Juin Juillet Août Septembre Octobre Novembre Décembre'.split(' '),'Dimanche Lundi Mardi Mercredi Jeudi Vendredi Samedi'.split(' '),'Dim Lun Mar Mer Jeu Ven Sam'.split(' '),1)};
})(window);
