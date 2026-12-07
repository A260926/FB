export function renderDocument(text,theme) {
  return {text:`${theme}: ${text}`,characters:[...text].length};
}
