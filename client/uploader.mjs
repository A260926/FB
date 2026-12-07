export function createLegacyUploader({base='',onProgress=()=>{},onComplete=()=>{},onError=()=>{}}={}){
  const uploader=new globalThis.Resumable({target:base+'/upload',method:'octet',chunkSize:4,forceChunkSize:false,simultaneousUploads:1,testChunks:true});
  uploader.on('fileProgress',file=>onProgress(file.progress()));uploader.on('fileSuccess',file=>onComplete(file.uniqueIdentifier));uploader.on('fileError',(_,message)=>onError(message));return uploader;
}
