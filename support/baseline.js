import Swal from '../src/sweetalert2.js';

const report = document.querySelector('#result');
const lines = [];
const check = (ok, message) => { if (!ok) throw new Error(message); };
const base = { animation: false, returnFocus: false, inputAutoFocus: false, showClass: { popup: '' }, hideClass: { popup: '' } };
try {
  let renders = 0;
  const instance = Swal.fire({ ...base, title: 'Before', input: 'text', inputValue: 'ab', didRender: () => renders++ });
  const input = instance.getInput();
  check(input instanceof HTMLInputElement && input.value === 'ab', 'text input production render');
  input.focus();
  input.value = 'aXb'; input.setSelectionRange(2, 2, 'forward');
  input.dispatchEvent(new InputEvent('input', { bubbles: true, inputType: 'insertText', data: 'X' }));
  instance.update({ title: 'After' });
  check(instance.getInput() === input && input.value === 'aXb', 'unrelated update preserves user value and node');
  check(document.activeElement === input && input.selectionStart === 2, 'focus and caret after unrelated render');
  check(instance.params.title === 'After' && renders === 2, 'update params and didRender');
  Swal.clickConfirm();
  const result = await instance;
  check(result.isConfirmed && result.value === 'aXb', 'confirmation reads actual edited DOM value');
  lines.push('SWAL_TEXT_OK value=aXb caret=2 renders=2 confirmed=aXb');

  const selectInstance = Swal.fire({ ...base, input: 'select', inputOptions: { uno: 'One', dos: 'Two' }, inputPlaceholder: 'Choose' });
  const select = selectInstance.getInput();
  check(select instanceof HTMLSelectElement && select.options.length === 3 && select.value === '', 'select population and placeholder');
  select.value = 'dos'; selectInstance.update({ html: 'Unrelated content' });
  check(selectInstance.getInput() === select && select.value === 'dos', 'upstream select preservation example');
  Swal.clickConfirm();
  const selected = await selectInstance;
  check(selected.isConfirmed && selected.value === 'dos', 'select confirmation');
  lines.push('SWAL_SELECT_OK options=3 preserved=dos confirmed=dos');

  const textareaInstance = Swal.fire({ ...base, input: 'textarea', inputValue: 'one\ntwo' });
  const textarea = textareaInstance.getInput();
  check(textarea instanceof HTMLTextAreaElement && textarea.value === 'one\ntwo', 'textarea initial value');
  textarea.value = 'edited\ntext';
  Swal.clickConfirm();
  const areaResult = await textareaInstance;
  check(areaResult.value === 'edited\ntext', 'textarea confirmation');
  lines.push('SWAL_TEXTAREA_OK multiline=preserved');
  report.dataset.status = 'pass'; report.textContent = lines.join('\n');
} catch (error) {
  report.dataset.status = 'fail'; report.textContent = error.stack || String(error);
}
