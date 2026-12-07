import {createLegacyUploader} from './uploader.mjs';const $=id=>document.getElementById(id);
const uploader=createLegacyUploader({onProgress:p=>$('state').textContent='进度 '+Math.round(p*100)+'%',onComplete:id=>{$('state').textContent='已完成 '+id;$('download').href='/download/'+id;},onError:m=>$('state').textContent=m});
uploader.assignBrowse($('choose'));$('start').onclick=()=>uploader.upload();$('cancel').onclick=()=>{uploader.cancel();$('state').textContent='本地停止';};
