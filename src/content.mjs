// This application accepts its own trusted local note documents, not untrusted HTML.
export function trustedFragment(document, html) {
  const template=document.createElement('template'); template.innerHTML=html; return template.content;
}
export function renderPreview(preview, editor) { preview.textContent=editor.getHTML(); }
