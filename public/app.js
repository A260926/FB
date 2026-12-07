/**
 * 双预览、源稿编辑、引用导航与导出前端。
 *
 * 注意：前端通过 POST /api/preview 获得装配结果；服务端每次读取当前源稿，
 * 同时回传 sourceVersion，前端据此检测“预览是否对应当前源稿”。
 */

import {
  createWorkbenchState,
  markAllStale,
  applyAssembly,
  sideSummary,
  exportSideBlock,
  backReferencesFor,
  SIDE_LABELS,
} from './workbench.mjs';
import {PREVIEW_STATUS} from '../src/preview.mjs';

const state = {
  source: null,
  variants: [],
  sourceVersion: 0,
  revision: 0,
  bridge: createWorkbenchState(1),
  dirty: false,
};

const $ = (selector, scope = document) => scope.querySelector(selector);
const $$ = (selector, scope = document) => [...scope.querySelectorAll(selector)];

function el(tag, attributes = {}, children = []) {
  const node = document.createElement(tag);
  for (const [key, value] of Object.entries(attributes || {})) {
    if (key === 'class') node.className = value;
    else if (key === 'text') node.textContent = value;
    else if (key.startsWith('on') && typeof value === 'function') {
      node.addEventListener(key.slice(2).toLowerCase(), value);
    } else if (value !== undefined && value !== null && value !== false) {
      node.setAttribute(key, value === true ? '' : String(value));
    }
  }
  for (const child of [].concat(children)) {
    if (child === null || child === undefined) continue;
    node.append(typeof child === 'string' ? document.createTextNode(child) : child);
  }
  return node;
}

/* -------------------------------------------------------------------------- */
/* 状态同步                                                                    */
/* -------------------------------------------------------------------------- */

async function fetchState() {
  const response = await fetch('/api/state');
  if (!response.ok) throw new Error(`读取工作区失败：HTTP ${response.status}`);
  return response.json();
}

function hydrate(data) {
  state.source = data.source;
  state.variants = data.variants;
  state.sourceVersion = data.sourceVersion;
  state.revision = data.revision;
  state.dirty = false;
  state.bridge = createWorkbenchState(data.sourceVersion);
  for (let index = 0; index < 2; index += 1) {
    state.bridge.sides[index].variantIndex = Math.min(index, data.variants.length - 1);
  }
}

/* -------------------------------------------------------------------------- */
/* 源稿编辑                                                                    */
/* -------------------------------------------------------------------------- */

function renderEditor() {  const host = $('#chapter-editor');
  host.replaceChildren();

  if (!state.source) return;

  const optionList = $('#option-list');
  optionList.replaceChildren(
    ...(state.source.options || []).map((option, index) =>
      el('span', {class: 'chip'}, [
        el('code', {text: String(option)}),
        el('button', {
          type: 'button',
          class: 'chip-remove',
          title: `删除选项 ${option}`,
          text: '×',
          onclick: () => {
            state.source.options.splice(index, 1);
            markDirty();
            renderEditor();
            renderVariants();
          },
        }),
      ])
    ),
    el('form', {
      class: 'inline-form',
      onsubmit: (event) => {
        event.preventDefault();
        const input = $('#new-option');
        const name = input.value.trim();
        if (!name) return;
        state.source.options = state.source.options || [];
        if (!state.source.options.includes(name)) state.source.options.push(name);
        input.value = '';
        markDirty();
        renderEditor();
        renderVariants();
      },
    }, [
      el('input', {id: 'new-option', placeholder: '新增选项名', 'aria-label': '新增选项名'}),
      el('button', {type: 'submit', text: '新增选项'}),
    ])
  );

  function chapterRow(chapter, depth, siblings, index) {
    const row = el('div', {class: 'chapter-row', style: `--depth:${depth}`}, [
      el('div', {class: 'chapter-branch'}),
      el('div', {class: 'chapter-box'}, [
        el('div', {class: 'chapter-line'}, [
          el('span', {class: 'chapter-id', text: chapter.id || '(缺少 id)'}),
          el('span', {class: 'chapter-title-text', text: chapter.title || '(无标题)'}),
          chapter.when ? el('span', {class: 'chapter-cond', text: `当 ${chapter.when}`}) : null,
        ]),
        el('div', {class: 'chapter-actions'}, [
          el('button', {
            type: 'button',
            class: 'mini',
            text: '编辑',
            title: `编辑 ${chapter.id}`,
            onclick: () => openChapterDialog(chapter),
          }),
          el('button', {
            type: 'button',
            class: 'mini',
            text: '上移',
            disabled: index === 0,
            onclick: () => moveChapter(siblings, index, -1),
          }),
          el('button', {
            type: 'button',
            class: 'mini',
            text: '下移',
            disabled: index === siblings.length - 1,
            onclick: () => moveChapter(siblings, index, 1),
          }),
          el('button', {
            type: 'button',
            class: 'mini',
            text: '加子章',
            onclick: () => addChild(chapter),
          }),
          el('button', {
            type: 'button',
            class: 'mini danger',
            text: '删除',
            onclick: () => removeChapter(siblings, index),
          }),
        ]),
      ]),
    ]);
    const children = el('div', {class: 'chapter-children'});
    for (const [childIndex, child] of (chapter.children || []).entries()) {
      children.append(chapterRow(child, depth + 1, chapter.children, childIndex));
    }
    row.append(children);
    return row;
  }

  for (const [index, chapter] of (state.source.chapters || []).entries()) {
    host.append(chapterRow(chapter, 0, state.source.chapters, index));
  }

  host.append(
    el('button', {
      type: 'button',
      class: 'add-root',
      text: '+ 添加顶章',
      onclick: () => addRoot(),
    })
  );
}

function markDirty() {
  state.dirty = true;
  state.bridge = markAllStale(state.bridge);
  renderPreviews();
  renderStatus();
}

function moveChapter(siblings, index, delta) {
  const target = index + delta;
  if (target < 0 || target >= siblings.length) return;
  [siblings[index], siblings[target]] = [siblings[target], siblings[index]];
  markDirty();
  renderEditor();
}

function removeChapter(siblings, index) {
  const chapter = siblings[index];
  if (!confirm(`删除章节 “${chapter.title || chapter.id}” 及其所有子章？`)) return;
  siblings.splice(index, 1);
  markDirty();
  renderEditor();
}

function addRoot() {
  if (state.source) openChapterDialog(null, null);
}

function addChild(chapter) {
  openChapterDialog(null, chapter);
}

let chapterSeed = 0;
function newChapter() {
  chapterSeed += 1;
  const stamp = Date.now().toString(36);
  return {
    id: `chapter-${stamp}-${chapterSeed}`,
    title: '新章节',
    body: [{type: 'paragraph', text: '正文段落。'}],
  };
}

/* -------------------------------------------------------------------------- */

function parseBodyText(text) {
  const lines = text
    .split('\n')
    .map((line) => line.trim())
    .filter(Boolean);
  const body = [];
  for (const line of lines) {
    const refMatch = line.match(/^@ref\s+(.+)$/);
    if (refMatch) {
      const parts = refMatch[1]
        .split(/[|｜]/)
        .map((part) => part.trim())
        .filter(Boolean);
      body.push({
        type: 'ref',
        target: parts[0],
        fallback: parts.slice(1),
      });
      continue;
    }
    body.push({type: 'paragraph', text: line});
  }
  return body;
}

function bodyToText(body) {
  return (body || [])
    .map((node) => {
      if (typeof node === 'string') return node;
      if (node.type === 'paragraph') return node.text;
      if (node.type === 'ref') {
        return `@ref ${[node.target, ...(node.fallback || [])].join(' | ')}`;
      }
      return '';
    })
    .filter(Boolean)
    .join('\n');
}

function openChapterDialog(chapter, parent = null) {
  const dialog = $('#chapter-dialog');
  const form = $('#chapter-form');
  const isNew = !chapter;
  $('#dialog-title').textContent = isNew
    ? parent
      ? `在 “${parent.title || parent.id}” 下新增子章`
      : '新增顶章'
    : `编辑章节：${chapter.id}`;
  $('#field-id').value = chapter ? chapter.id : newChapter().id;
  $('#field-title').value = chapter ? chapter.title : '新章节';
  $('#field-when').value = chapter ? chapter.when || '' : '';
  $('#field-body').value = chapter ? bodyToText(chapter.body) : '正文段落。';
  $('#field-children').value = chapter && chapter.children ? chapter.children.length : 0;
  form.dataset.editId = chapter ? chapter.id : '';
  form.dataset.parentId = parent ? parent.id : '';

  $('#dialog-hint').textContent =
    '正文每行一段；引用写成 @ref 目标id | 候选id | 候选id。编号和引用文字由装配自动生成。';

  dialog.showModal();
  $('#field-title').focus();
  $('#field-title').select();
}

function findChapterById(id, chapters = state.source.chapters) {
  for (const chapter of chapters) {
    if (chapter.id === id) return chapter;
    if (chapter.children) {
      const found = findChapterById(id, chapter.children);
      if (found) return found;
    }
  }
  return null;
}

function handleChapterSubmit(event) {
  event.preventDefault();
  const dialog = $('#chapter-dialog');
  const editingId = event.currentTarget.dataset.editId;
  const parentId = event.currentTarget.dataset.parentId;
  const target = editingId ? findChapterById(editingId) : null;

  const title = $('#field-title').value.trim();
  const when = $('#field-when').value.trim();
  const body = parseBodyText($('#field-body').value);
  const newId = $('#field-id').value.trim();

  if (target) {
    // 改标题不影响 id；改 id 会改变引用解析，必须显式确认。
    target.title = title;
    if (when) target.when = when;
    else delete target.when;
    target.body = body;
    if (newId && newId !== target.id) {
      if (confirm('修改章节 id 会改变引用解析。继续？')) target.id = newId;
    }
  } else {
    const chapter = {
      id: newId || newChapter().id,
      title: title || '新章节',
      body,
    };
    if (when) chapter.when = when;
    const parent = parentId ? findChapterById(parentId) : null;
    if (parent) {
      parent.children = parent.children || [];
      parent.children.push(chapter);
    } else {
      state.source.chapters.push(chapter);
    }
  }
  markDirty();
  renderEditor();
  dialog.close();
}

/* -------------------------------------------------------------------------- */
/* 变体编辑                                                                    */
/* -------------------------------------------------------------------------- */

function renderVariants() {
  const host = $('#variant-editor');
  host.replaceChildren();
  if (!state.variants || state.source === null) return;

  state.variants.forEach((variant, index) => {
    const optionRows = (state.source.options || []).map((option) =>
      el('label', {class: 'option-toggle'}, [
        el('input', {
          type: 'checkbox',
          checked: Boolean(variant.options[option]),
          onchange: (event) => {
            variant.options[option] = event.currentTarget.checked;
            markDirty();
            renderPreviews();
          },
        }),
        el('span', {text: String(option)}),
      ])
    );
    const unknownOptions = Object.keys(variant.options).filter(
      (name) => !(state.source.options || []).includes(name)
    );

    host.append(
      el('div', {class: 'variant-card'}, [
        el('div', {class: 'variant-head'}, [
          el('span', {class: 'variant-badge', text: `变体 ${index + 1}`}),
          el('input', {
            class: 'variant-name',
            value: variant.name,
            'aria-label': `变体 ${index + 1} 名称`,
            oninput: (event) => {
              variant.name = event.currentTarget.value;
              markDirty();
            },
          }),
        ]),
        el('div', {class: 'option-grid'}, optionRows.length ? optionRows : [el('span', {class: 'muted', text: '尚未声明选项'})]),
        unknownOptions.length
          ? el('div', {class: 'variant-warning'}, [
              el('span', {text: '配置中存在未声明选项：'}),
              ...unknownOptions.map((name) =>
                el('span', {class: 'chip-invalid'}, [
                  el('code', {text: name}),
                  el('button', {
                    type: 'button',
                    text: '×',
                    onclick: () => {
                      delete variant.options[name];
                      markDirty();
                      renderVariants();
                    },
                  }),
                ])
              ),
            ])
          : null,
      ])
    );
  });
}

/* -------------------------------------------------------------------------- */
/* 保存与装配                                                                  */
/* -------------------------------------------------------------------------- */

async function saveSource() {
  const response = await fetch('/api/source', {
    method: 'POST',
    headers: {'content-type': 'application/json'},
    body: JSON.stringify({
      source: state.source,
      variants: state.variants,
    }),
  });
  const data = await response.json().catch(() => ({error: '响应不是 JSON'}));
  if (!response.ok) {
    toast(`保存失败：${data.error || response.status}`, 'error');
    return false;
  }
  state.source = {...state.source};
  state.sourceVersion = data.sourceVersion;
  state.revision = data.revision;
  state.variants = data.variants;
  state.dirty = false;
  state.bridge = {...state.bridge, sourceVersion: data.sourceVersion};
  toast(`源稿已保存为 v${state.sourceVersion}，两侧预览待重新装配`, 'info');
  renderStatus();
  renderPreviews();
  return true;
}

async function assembleSide(sideIndex) {
  if (state.dirty) {
    toast('有未保存的编辑。装配使用已保存的源稿，请先保存。', 'error');
    return;
  }
  const side = state.bridge.sides[sideIndex];
  const variantIndex = side.variantIndex;
  const status = $('#preview-status-' + SIDE_LABELS[sideIndex]);
  status.textContent = '正在装配…';

  let payload;
  try {
    const response = await fetch('/api/preview', {
      method: 'POST',
      headers: {'content-type': 'application/json'},
      body: JSON.stringify({
        variantIndex,
        sourceVersion: state.bridge.sourceVersion,
      }),
    });
    payload = await response.json();
    if (!response.ok) {
      throw Object.assign(new Error(payload.error || `HTTP ${response.status}`), {
        httpStatus: response.status,
      });
    }
  } catch (error) {
    // 请求/版本问题不是源稿结构错误：保留上一次成功预览，仅标记为待重新装配。
    // 若服务端返回了新的当前版本号，则同步过来，避免反复用旧版本请求。
    const currentVersion =
      Number.isInteger(payload?.currentSourceVersion)
        ? payload.currentSourceVersion
        : state.bridge.sourceVersion;
    const bridge = {...state.bridge, sourceVersion: currentVersion};
    bridge.sides = bridge.sides.map((entry, index) =>
      index === sideIndex
        ? {
            ...entry,
            status: entry.result ? PREVIEW_STATUS.STALE : PREVIEW_STATUS.IDLE,
            stale: true,
            failure: null,
            attemptedVersion: currentVersion,
          }
        : entry
    );
    state.bridge = bridge;
    const prefix =
      error.httpStatus === 409 ? '源稿版本已变化' : '预览请求失败';
    toast(`${prefix}：${error.message}；保留上一次成功预览`, 'error');
    renderPreviews();
    return;
  }

  state.bridge = applyAssembly(state.bridge, sideIndex, {
    variantIndex,
    sourceVersion: payload.sourceVersion,
    result: {
      chapters: payload.chapters,
      references: payload.references,
      errors: payload.errors,
    },
  });
  if (!payload.ok) {
    // 如果服务端本次装配失败，同时把当前源稿视为未成功装配。
    toast(`变体 ${payload.variantName} 装配失败，保留上一次成功预览`, 'error');
  }
  renderPreviews();
  renderStatus();
}

async function assembleBoth() {
  for (let index = 0; index < state.bridge.sides.length; index += 1) {
    await assembleSide(index);
  }
}

/* -------------------------------------------------------------------------- */
/* 预览渲染                                                                    */
/* -------------------------------------------------------------------------- */

function severityClass(error) {
  return error.severity === 'warning' ? 'warn' : 'error';
}

function renderErrorList(errors, host) {
  if (!errors || errors.length === 0) {
    host.append(el('div', {class: 'empty', text: '没有装配错误'}));
    return;
  }
  for (const error of errors) {
    const extra = [];
    if (error.code === 'UNRESOLVED_REFERENCE' && error.hiddenCandidates) {
      extra.push(
        el('ul', {class: 'candidate-list'},
          error.hiddenCandidates.map((candidate) => {
            if (!candidate.exists) {
              return el('li', {text: `候选 ${candidate.id}：章节不存在`});
            }
            if (candidate.visible) {
              return el('li', {text: `候选 ${candidate.id}：可见`});
            }
            return el('li', null, candidate.hiddenBy.map((note) =>
              note.kind === 'ancestor-hidden'
                ? `候选 ${candidate.id}：被祖先 “${note.chapterId}” 的条件 “${note.condition}” 隐藏`
                : `候选 ${candidate.id}：自身条件 “${note.condition}” 不成立而隐藏`
            ));
          })
        )
      );
    }
    if (error.code === 'DUPLICATE_FALLBACK') {
      extra.push(
        el('div', {class: 'error-extra', text: `重复位置：${error.path}（首次：${error.firstPath}）`})
      );
    }
    if (error.code === 'UNKNOWN_OPTION') {
      extra.push(
        el('div', {class: 'error-extra', text: `位置：${error.path}；已声明：${(error.declaredOptions || []).join('、') || '无'}`})
      );
    }
    if (error.code === 'CHAPTER_CYCLE') {
      extra.push(el('div', {class: 'error-extra', text: `环路径：${(error.cyclePath || []).join(' → ')}`}));
    }
    if (error.code === 'DUPLICATE_CHAPTER_ID') {
      extra.push(el('div', {class: 'error-extra', text: `重复位置：${error.path}；首次：${error.firstPath}`}));
    }
    host.append(
      el('div', {class: `error-card ${severityClass(error)}`}, [
        el('div', {class: 'error-head'}, [
          el('code', {text: error.code}),
          el('span', {class: 'error-path', text: error.path}),
        ]),
        el('div', {class: 'error-message', text: error.message}),
        ...extra,
      ])
    );
  }
}

function renderPreviewBody(sideIndex, result) {
  const host = $('#preview-body-' + SIDE_LABELS[sideIndex]);
  host.replaceChildren();
  if (!result) {
    host.append(
      el('div', {class: 'placeholder', text: '尚无预览。点击“装配此侧”或“装配两侧”。'})
    );
    return;
  }
  if (result.chapters.length === 0) {
    host.append(el('div', {class: 'placeholder', text: '没有可见章节。'}));
  }

  for (const chapter of result.chapters) {
    const headingTag = `h${Math.min(chapter.depth + 1, 6)}`;
    const section = el('section', {
      class: 'preview-chapter',
      id: `preview-${SIDE_LABELS[sideIndex]}-chapter-${chapter.id}`,
      'data-chapter-id': chapter.id,
    }, [
      el(headingTag, {class: 'preview-heading'}, [
        el('button', {
          type: 'button',
          class: 'chapter-number',
          title: `定位并反查 ${chapter.id}`,
          text: chapter.number,
          onclick: () => selectChapter(sideIndex, chapter.id),
        }),
        el('span', {class: 'preview-title', text: chapter.title}),
      ]),
    ]);

    for (const node of chapter.body || []) {
      if (node.type === 'paragraph') {
        section.append(el('p', {text: node.text}));
      } else if (node.type === 'ref') {
        if (node.resolvedTarget) {
          section.append(
            el('p', {class: 'ref-line'}, [
              el('button', {
                type: 'button',
                class: `xref${node.viaFallback ? ' via-fallback' : ''}`,
                'data-ref-from': chapter.id,
                'data-ref-target': node.target,
                'data-resolved': node.resolvedTarget,
                title: node.viaFallback
                  ? `目标 ${node.target} 不可见，经 fallback 解析到 ${node.resolvedTarget}`
                  : `跳转到 ${node.resolvedTarget}`,
                text: node.text,
                onclick: () => {
                  hiliteRef(chapter.id, node.target);
                  jumpToChapter(sideIndex, node.resolvedTarget);
                },
              }),
              node.viaFallback
                ? el('span', {class: 'badge', text: 'fallback'})
                : null,
            ])
          );
        } else {
          section.append(
            el('p', {class: 'ref-line'}, [
              el('button', {
                type: 'button',
                class: 'ref-unresolved',
                'data-ref-from': chapter.id,
                'data-ref-target': node.target,
                title: `未解析引用：${node.target}。点击查看候选与隐藏条件`,
                text: node.text,
                onclick: () => {
                  hiliteRef(chapter.id, node.target);
                  selectChapter(sideIndex, node.target);
                },
              }),
              el('span', {class: 'badge danger', text: '未解析'}),
            ])
          );
        }
      }
    }
    host.append(section);
  }
}

function selectChapter(sideIndex, chapterId) {
  state.bridge.selectedChapterId = chapterId;
  state.bridge.selectedSide = sideIndex;
  renderInspector();
  jumpToChapter(sideIndex, chapterId);
}

function jumpToChapter(sideIndex, chapterId) {
  const anchor = document.getElementById(
    `preview-${SIDE_LABELS[sideIndex]}-chapter-${chapterId}`
  );
  if (!anchor) return;
  anchor.scrollIntoView({behavior: 'smooth', block: 'start'});
  $$('.preview-chapter.flash').forEach((node) => node.classList.remove('flash'));
  anchor.classList.add('flash');
  setTimeout(() => anchor.classList.remove('flash'), 1200);
}

function hiliteRef(from, target) {
  $$('.xref-active').forEach((node) => node.classList.remove('xref-active'));
  $$(`[data-ref-from="${CSS.escape(from)}"][data-ref-target="${CSS.escape(target)}"]`).forEach(
    (node) => node.classList.add('xref-active')
  );
}

function renderInspector() {
  const host = $('#inspector-body');
  host.replaceChildren();
  const sideIndex = state.bridge.selectedSide;
  const side = state.bridge.sides[sideIndex];
  const chapterId = state.bridge.selectedChapterId;

  if (!chapterId) {
    host.append(el('div', {class: 'placeholder', text: '点击预览中的章节编号，查看最终位置与反查引用。'}));
    return;
  }

  if (!side.result) {
    host.append(el('div', {class: 'placeholder', text: '该侧尚无预览结果。'}));
    return;
  }

  const chapter = side.result.chapters.find((entry) => entry.id === chapterId);
  const chapterRefs = side.result.references.filter(
    (reference) => reference.from === chapterId
  );
  const back = backReferencesFor(state.bridge, sideIndex, chapterId);

  host.append(
    el('div', {class: 'inspect-section'}, [
      el('div', {class: 'inspect-label', text: '最终章节（按当前装配）'}),
      chapter
        ? el('div', {class: 'inspect-chapter'}, [
            el('span', {class: 'number', text: chapter.number}),
            el('span', {class: 'title', text: chapter.title}),
            el('code', {class: 'id', text: chapter.id}),
            chapter.when ? el('span', {class: 'muted', text: `当 ${chapter.when}`}) : null,
          ])
        : el('div', {class: 'muted', text: `当前预览中不可见：${chapterId}`}),
    ])
  );

  host.append(
    el('div', {class: 'inspect-section'}, [
      el('div', {class: 'inspect-label', text: `该章发出的引用（${chapterRefs.length}）`}),
      chapterRefs.length
        ? el('ul', {class: 'inspect-list'}, chapterRefs.map((reference) =>
            el('li', null, [
              el('code', {text: `${reference.target}`}),
              el('span', {
                text: reference.resolvedTarget
                  ? ` → ${reference.resolvedNumber} ${reference.resolvedTitle}`
                  : ' → 未解析',
                class: reference.resolvedTarget ? '' : 'danger-text',
              }),
              reference.viaFallback
                ? el('span', {class: 'badge', text: 'fallback'})
                : null,
            ])
          ))
        : el('div', {class: 'muted', text: '没有引用'}),
    ])
  );

  host.append(
    el('div', {class: 'inspect-section'}, [
      el('div', {class: 'inspect-label', text: `谁引用了此章（解析到此处 ${back.resolved.length} 条）`}),
      back.resolved.length
        ? el('ul', {class: 'inspect-list'}, back.resolved.map((reference) =>
            el('li', null, [
              el('code', {text: `${reference.from}`}),
              el('span', {text: ` 的引用 ${reference.target}`}),
              reference.viaFallback
                ? el('span', {class: 'badge', text: `fallback[${reference.fallbackIndex}]`})
                : null,
              el('button', {
                type: 'button',
                class: 'mini',
                text: '定位',
                onclick: () => jumpToChapter(sideIndex, reference.from),
              }),
            ])
          ))
        : el('div', {class: 'muted', text: '没有引用解析到此章'}),
      back.direct.length
        ? el('div', {class: 'inspect-sub'}, [
            el('div', {class: 'inspect-label', text: `直接声明指向此章但解析到别处（${back.direct.length}）`}),
            el('ul', {class: 'inspect-list'}, back.direct.map((reference) =>
              el('li', null, [
                el('code', {text: reference.from}),
                el('span', {text: ` 的引用 → ${reference.resolvedNumber} ${reference.resolvedTitle}` }),
              ])
            )),
          ])
        : null,
    ])
  );
}

function renderPreviewSide(sideIndex) {
  const side = state.bridge.sides[sideIndex];
  const label = SIDE_LABELS[sideIndex];
  const statusHost = $('#preview-status-' + label);
  const metaHost = $('#preview-meta-' + label);
  const versionHost = $('#preview-version-' + label);
  const variantSelect = $('#variant-select-' + label);

  variantSelect.replaceChildren(
    ...state.variants.map((variant, index) =>
      el('option', {
        value: index,
        text: `${index + 1}. ${variant.name}`,
        selected: index === side.variantIndex,
      })
    )
  );
  variantSelect.disabled = state.variants.length === 0;
  variantSelect.onchange = (event) => {
    const variantIndex = Number(event.currentTarget.value);
    state.bridge.sides[sideIndex].variantIndex = variantIndex;
    state.bridge.sides[sideIndex].stale = true;
    if (side.status === PREVIEW_STATUS.OK || side.status === PREVIEW_STATUS.WARN) {
      state.bridge.sides[sideIndex].status = PREVIEW_STATUS.STALE;
    }
    renderPreviews();
    renderStatus();
  };

  statusHost.textContent = sideSummary(side);
  statusHost.className = `preview-status status-${side.status}`;

  versionHost.textContent = side.result
    ? `显示：源稿 v${side.resultVersion}`
    : '显示：无';
  versionHost.className = side.result && side.resultVersion !== state.bridge.sourceVersion
    ? 'preview-version outdated'
    : 'preview-version';

  metaHost.replaceChildren();
  if (side.result) {
    metaHost.append(
      el('span', {text: `${side.result.chapters.length} 章`}),
      el('span', {text: `· ${side.result.references.length} 条引用`}),
      side.stale
        ? el('span', {class: 'stale-flag', text: '· 待重新装配'})
        : null
    );
  }

  const errorHost = $('#preview-errors-' + label);
  errorHost.replaceChildren();
  if (side.failure && side.status === PREVIEW_STATUS.FAILED) {
    errorHost.append(
      el('div', {class: 'failure-banner'}, [
        el('strong', {text: `装配失败（源稿 v${side.failure.sourceVersion}）`}),
        side.result
          ? el('span', {text: `；保留源稿 v${side.resultVersion} 的上一次成功预览`})
          : el('span', {text: '；没有可保留的旧预览'}),
      ])
    );
  }
  renderErrorList(
    side.failure && side.status === PREVIEW_STATUS.FAILED
      ? side.failure.errors
      : side.result && side.result.errors,
    errorHost
  );

  renderPreviewBody(sideIndex, side.result);
  renderExportSide(sideIndex);
}

function renderExportSide(sideIndex) {
  const side = state.bridge.sides[sideIndex];
  const label = SIDE_LABELS[sideIndex];
  const button = $('#export-' + label);
  const hint = $('#export-hint-' + label);
  const block = exportSideBlock(state.bridge, sideIndex);
  button.disabled = !block.allowed;
  hint.textContent = block.allowed
    ? `可导出：源稿 v${side.resultVersion} · ${state.variants[side.variantIndex]?.name || '变体'}`
    : block.message;
  hint.className = block.allowed ? 'export-hint ok' : 'export-hint blocked';
}

function renderPreviews() {
  if (!state.variants || state.variants.length === 0) return;
  renderPreviewSide(0);
  renderPreviewSide(1);
  renderInspector();
  renderStatus();
}

function renderStatus() {
  const badge = $('#source-version');
  badge.textContent = `源稿 v${state.bridge.sourceVersion}${state.dirty ? '（未保存的编辑）' : ''}`;
  badge.className = state.dirty ? 'version-badge dirty' : 'version-badge';
  $('#save-button').disabled = !state.dirty;
  $('#assemble-all').disabled = false;
}

/* -------------------------------------------------------------------------- */
/* 导出                                                                        */
/* -------------------------------------------------------------------------- */

async function exportSide(sideIndex) {
  const side = state.bridge.sides[sideIndex];
  const label = SIDE_LABELS[sideIndex];
  if (state.dirty) {
    toast('有未保存的编辑。请先保存源稿，再重新装配并导出。', 'error');
    return;
  }
  const block = exportSideBlock(state.bridge, sideIndex);
  if (!block.allowed) {
    toast(block.message, 'error');
    return;
  }
  try {
    const response = await fetch('/api/export', {
      method: 'POST',
      headers: {'content-type': 'application/json'},
      body: JSON.stringify({
        variantIndex: side.variantIndex,
        sourceVersion: side.resultVersion,
      }),
    });
    const data = await response.json().catch(() => ({error: '响应不是 JSON'}));
    if (!response.ok) {
      const details = data.unresolvedReferences
        ? data.unresolvedReferences.map(describeUnresolved).join('\n')
        : data.errors
          ? data.errors
              .map((error) => `${error.code} ${error.path}：${error.message}`)
              .join('\n')
          : data.error || `HTTP ${response.status}`;
      showExportFailure(data, details);
      if (data.currentSourceVersion && data.currentSourceVersion !== state.bridge.sourceVersion) {
        state.bridge = {
          ...state.bridge,
          sourceVersion: data.currentSourceVersion,
        };
        toast(`源稿已是 v${data.currentSourceVersion}，请重新装配`, 'error');
        renderPreviews();
      }
      return;
    }
    downloadHtml(data.filename || 'manual.html', data.html);
    toast(`已导出 ${label} 侧：${data.variantName} · 源稿 v${data.sourceVersion}`, 'info');
  } catch (error) {
    toast(`导出失败：${error.message}`, 'error');
  }
}

function describeUnresolved(reference) {
  const candidates = (reference.hiddenCandidates || [])
    .map((candidate) => {
      if (!candidate.exists) return `候选 ${candidate.id} 不存在`;
      const notes = (candidate.hiddenBy || [])
        .map((note) =>
          note.kind === 'ancestor-hidden'
            ? `被祖先 ${note.chapterId} 的条件 “${note.condition}” 隐藏`
            : `自身条件 “${note.condition}” 不成立`
        )
        .join('，');
      return `候选 ${candidate.id}：${notes || '不可见'}`;
    })
    .join('；');
  return `${reference.from} → ${reference.target}（${reference.refPath}）：${candidates}`;
}

function showExportFailure(payload, details) {
  const dialog = $('#export-error-dialog');
  $('#export-error-body').textContent = `${payload.message || payload.error || '导出被阻止'}\n\n${details}`;
  if (dialog.showModal) dialog.showModal();
  else alert(details);
  toast('导出被阻止', 'error');
}

function downloadHtml(filename, html) {
  const blob = new Blob([html], {type: 'text/html; charset=utf-8'});
  const url = URL.createObjectURL(blob);
  const anchor = document.createElement('a');
  anchor.href = url;
  anchor.download = filename.endsWith('.html') ? filename : `${filename}.html`;
  document.body.append(anchor);
  anchor.click();
  anchor.remove();
  setTimeout(() => URL.revokeObjectURL(url), 2000);
}

/* -------------------------------------------------------------------------- */
/* 提示                                                                        */
/* -------------------------------------------------------------------------- */

let toastTimer = null;
function toast(message, kind = 'info') {
  const host = $('#toast');
  host.textContent = message;
  host.className = `toast show ${kind}`;
  clearTimeout(toastTimer);
  toastTimer = setTimeout(() => {
    host.className = 'toast';
  }, 4200);
}

/* -------------------------------------------------------------------------- */
/* 绑定                                                                        */
/* -------------------------------------------------------------------------- */

function bind() {
  $('#save-button').addEventListener('click', saveSource);
  $('#assemble-all').addEventListener('click', assembleBoth);
  $('#assemble-a').addEventListener('click', () => assembleSide(0));
  $('#assemble-b').addEventListener('click', () => assembleSide(1));
  $('#export-A').addEventListener('click', () => exportSide(0));
  $('#export-B').addEventListener('click', () => exportSide(1));
  $('#chapter-form').addEventListener('submit', handleChapterSubmit);
  $('#chapter-cancel').addEventListener('click', () => $('#chapter-dialog').close());
  $('#export-error-close').addEventListener('click', () => $('#export-error-dialog').close());
  window.addEventListener('beforeunload', (event) => {
    if (state.dirty) {
      event.preventDefault();
      event.returnValue = '';
    }
  });
}

async function init() {
  bind();
  try {
    hydrate(await fetchState());
  } catch (error) {
    toast(error.message, 'error');
    return;
  }
  renderVariants();
  renderEditor();
  renderPreviews();
  renderStatus();
}

init();
