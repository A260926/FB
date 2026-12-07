'use strict';
// Author compatibility adapter for supported Node 22+ / modern browsers.
// Replaces legacy ES compatibility packages; not copied from those packages.
exports.entries=Object.entries;
exports.has=(value,key)=>Object.prototype.hasOwnProperty.call(value,key);
exports.warning=(condition,message)=>{if(!condition)console.warn('Warning: '+message);};
