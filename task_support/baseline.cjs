// Only existing production behavior is tested here. No page-selective flatten implementation.
const assert = require('node:assert/strict');
const { PDFDocument, PDFName, PDFDict, PDFRef, decodePDFRawStream } = require('./load-source.cjs');
const annotationRefs = page => page.node.Annots()?.asArray().map(String) ?? [];
async function main() {
  const doc = await PDFDocument.create();
  const [first, second] = [doc.addPage([300, 300]), doc.addPage([300, 300])];
  const form = doc.getForm();
  const text = form.createTextField('review.shared');
  text.setText('before');
  text.addToPage(first, { x: 20, y: 210, width: 120, height: 25 });
  text.addToPage(second, { x: 20, y: 210, width: 120, height: 25 });
  const check = form.createCheckBox('review.confirmed');
  check.addToPage(first, { x: 20, y: 160, width: 20, height: 20 });
  check.addToPage(second, { x: 20, y: 160, width: 20, height: 20 });
  check.check();
  form.updateFieldAppearances();
  assert.equal(text.acroField.getWidgets().length, 2);
  assert.equal(check.acroField.getWidgets().length, 2);
  const [t0, t1] = text.acroField.getWidgets();
  assert.equal(t0.dict.get(PDFName.of('Parent')), text.ref);
  assert.equal(t1.dict.get(PDFName.of('Parent')), text.ref);
  assert.equal(annotationRefs(first).length, 2);
  assert.equal(annotationRefs(second).length, 2);
  console.log('PDFLIB_SHARED_WIDGET_GRAPH_OK');

  const loaded = await PDFDocument.load(await doc.save());
  const loadedForm = loaded.getForm();
  assert.equal(loadedForm.getTextField('review.shared').getText(), 'before');
  assert.equal(loadedForm.getTextField('review.shared').acroField.getWidgets().length, 2);
  assert.equal(loadedForm.getCheckBox('review.confirmed').isChecked(), true);
  loadedForm.getTextField('review.shared').setText('after');
  loadedForm.getCheckBox('review.confirmed').uncheck();
  loadedForm.updateFieldAppearances();
  assert.equal(loadedForm.getTextField('review.shared').getText(), 'after');
  assert.equal(loadedForm.getCheckBox('review.confirmed').isChecked(), false);
  console.log('PDFLIB_SAVE_RELOAD_EDIT_OK');

  const pages = loaded.getPages();
  const priorAPs = [];
  for (const f of loadedForm.getFields()) {
    for (const widget of f.acroField.getWidgets()) {
      let ref = widget.getNormalAppearance();
      if (ref instanceof PDFDict) ref = ref.get(PDFName.of('Off'));
      assert(ref instanceof PDFRef);
      priorAPs.push(String(ref));
    }
  }
  loadedForm.flatten({ updateFieldAppearances: false });
  assert.equal(loadedForm.getFields().length, 0);
  const usedAPs = [];
  for (const page of pages) {
    const resources = page.node.Resources();
    const xobjects = resources.lookup(PDFName.of('XObject'), PDFDict);
    assert.equal(xobjects.entries().length, 2);
    usedAPs.push(...xobjects.entries().map(([, ref]) => String(ref)));
    const decoded = page.node.Contents().asArray().map(ref => {
      const stream = loaded.context.lookup(ref);
      return stream.getContentsString ? stream.getContentsString() : Buffer.from(decodePDFRawStream(stream).decode()).toString('latin1');
    }).join('\n');
    assert.equal((decoded.match(/\sDo\b/g) ?? []).length, 2);
  }
  assert.deepEqual(usedAPs.sort(), priorAPs.sort());
  const reopened = await PDFDocument.load(await loaded.save());
  assert.equal(reopened.getForm().getFields().length, 0);
  assert.equal(reopened.getPages().length, 2);
  console.log('PDFLIB_EXISTING_WHOLE_FORM_FLATTEN_OK');
}
main().catch(err => { console.error(err); process.exitCode = 1; });
