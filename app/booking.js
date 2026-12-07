(function(root){
root.Booking={mount(fields,options={}){return fields.map(field=>new Pikaday(Object.assign({field,bound:false,defaultDate:new Date(2024,3,9),setDefaultDate:true,numberOfMonths:2,parse:Profiles.en.parse,toString:Profiles.en.toString,i18n:Profiles.en.i18n,firstDay:0},options)));}};
})(window);
