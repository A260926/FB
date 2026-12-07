/**
 * 手册装配核心、预览状态机、导出限制与真实 HTTP 往返的端到端测试。
 *
 * 说明：taskcheck.sh 断言 TAP 风格的 `# pass N` 汇总，而 Node 26 的默认报告器
 * 输出 `ℹ pass N`（TAP 报告器才是 `# pass N`）。为保证 `sh taskcheck.sh` 在两种
 * Node 版本下都可判定，这里在测试结束时额外输出一份基于真实计数的 TAP 汇总。
 * Node 22 的 TAP 报告器也会输出汇总，grep 断言只取存在性，重复不影响判定。
 */

import nodeTest from 'node:test';
import assert from 'node:assert/strict';
import {mkdtemp, rm, writeFile} from 'node:fs/promises';
import {readFileSync} from 'node:fs';
import {join} from 'node:path';
import {tmpdir} from 'node:os';

const summary = {passed: 0, failed: 0};

function test(name, fn) {
  nodeTest(name, async (t) => {
    try {
      await fn(t);
      summary.passed += 1;
    } catch (error) {
      summary.failed += 1;
      throw error;
    }
  });
}

process.on('exit', () => {
  // 仅作为 taskcheck.sh 的兼容汇总；断言失败时 fail 计数如实反映。
  process.stdout.write(
    `\n# tests ${summary.passed + summary.failed}\n` +
      `# pass ${summary.passed}\n` +
      `# fail ${summary.failed}\n` +
      `# skipped 0\n`
  );
});

import {assembleManual, canPreviewAssembly} from '../src/core.mjs';
import {
  createPreviewSide,
  applyPreviewAttempt,
  markPreviewStale,
  exportBlocker,
  canExportPreview,
  findBackReferences,
  PREVIEW_STATUS,
  EXPORT_BLOCK_REASON,
} from '../src/preview.mjs';
import {renderArticleHtml} from '../src/export.mjs';
import {createServer} from '../server.mjs';
import {createHttpRoundTrip} from './http-harness.mjs';

const fixture = JSON.parse(
  readFileSync(new URL('../fixtures/manual.json', import.meta.url), 'utf8')
);

function codes(result) {
  return result.errors.map((error) => error.code);
}

/* -------------------------------------------------------------------------- */
/* 1. 条件剪枝                                                                 */
/* -------------------------------------------------------------------------- */

test('条件剪枝：隐藏父章连同子章一起隐藏，子章不上浮', () => {
  const source = {
    options: ['pro', 'beta'],
    chapters: [
      {
        id: 'guide',
        title: '指南',
        children: [
          {id: 'install', title: '安装', when: 'pro'},
          {id: 'legacy', title: '旧版', when: 'pro && beta'},
        ],
      },
      {id: 'appendix', title: '附录', when: 'beta'},
    ],
  };

  const plain = assembleManual(source, {pro: false, beta: false});
  assert.deepEqual(
    plain.chapters.map((chapter) => chapter.id),
    ['guide']
  );

  const full = assembleManual(source, {pro: true, beta: true});
  assert.deepEqual(
    full.chapters.map((chapter) => [chapter.id, chapter.number]),
    [
      ['guide', '1'],
      ['install', '1.1'],
      ['legacy', '1.2'],
      ['appendix', '2'],
    ]
  );

  // 父章条件为假时，子章即便自身条件为真也不得出现在顶层。
  const parentOff = {
    options: ['enable'],
    chapters: [
      {
        id: 'hidden-parent',
        title: '隐藏父章',
        when: 'enable',
        children: [{id: 'child', title: '子章'}],
      },
      {id: 'sibling', title: '兄弟章'},
    ],
  };
  const pruned = assembleManual(parentOff, {enable: false});
  assert.deepEqual(
    pruned.chapters.map((chapter) => chapter.id),
    ['sibling']
  );
  assert.equal(pruned.chapters[0].number, '1');
});

/* -------------------------------------------------------------------------- */
/* 2. 层级编号                                                                 */
/* -------------------------------------------------------------------------- */

test('层级编号：同级从 1 递增，隐藏同级不占号', () => {
  const source = {
    options: ['pro'],
    chapters: [
      {id: 'alpha', title: 'A'},
      {id: 'hidden-one', title: '隐藏一', when: 'pro'},
      {
        id: 'beta',
        title: 'B',
        children: [
          {id: 'b1', title: 'B1'},
          {id: 'skip', title: 'B2-跳过', when: 'pro'},
          {id: 'b3', title: 'B3'},
        ],
      },
      {id: 'hidden-two', title: '隐藏二', when: 'pro'},
      {id: 'gamma', title: 'C'},
    ],
  };

  const result = assembleManual(source, {pro: false});
  assert.deepEqual(
    result.chapters.map((chapter) => [chapter.id, chapter.number]),
    [
      ['alpha', '1'],
      ['beta', '2'],
      ['b1', '2.1'],
      ['b3', '2.2'],
      ['gamma', '3'],
    ]
  );
});

test('层级编号：三层嵌套编号逐级拼接', () => {
  const source = {
    options: [],
    chapters: [
      {
        id: 'one',
        title: '一',
        children: [
          {
            id: 'one-one',
            title: '一·一',
            children: [{id: 'one-one-one', title: '一·一·一'}],
          },
          {id: 'one-two', title: '一·二'},
        ],
      },
      {id: 'two', title: '二'},
    ],
  };
  const result = assembleManual(source, {});
  assert.deepEqual(
    result.chapters.map((chapter) => chapter.number),
    ['1', '1.1', '1.1.1', '1.2', '2']
  );
});

/* -------------------------------------------------------------------------- */
/* 3. 同名章节                                                                 */
/* -------------------------------------------------------------------------- */

test('同名章节：引用按 id 解析而非标题；标题不影响编号与解析', () => {
  const source = {
    options: ['pro'],
    chapters: [
      {
        id: 'intro',
        title: '介绍',
        body: [
          {type: 'ref', target: 'basic'},
          {type: 'ref', target: 'advanced', fallback: ['basic']},
        ],
      },
      {id: 'basic', title: '操作', when: 'not pro', body: []},
      {id: 'advanced', title: '操作', when: 'pro', body: []},
    ],
  };

  const standard = assembleManual(source, {pro: false});
  assert.equal(standard.references[0].resolvedTarget, 'basic');
  assert.equal(standard.references[0].resolvedNumber, '2');
  assert.equal(standard.references[1].resolvedTarget, 'basic');
  assert.equal(standard.references[1].viaFallback, true);
  assert.equal(standard.chapters[1].number, '2');
  assert.equal(standard.chapters[1].title, '操作');

  const pro = assembleManual(source, {pro: true});
  assert.deepEqual(
    pro.chapters.map((chapter) => chapter.id),
    ['intro', 'advanced']
  );
  assert.equal(pro.references[0].resolvedTarget, null);
  // 第二个引用目标可见，直接解析。
  assert.equal(pro.references[1].resolvedTarget, 'advanced');
  assert.equal(pro.references[0].text.includes('未解析'), true);

  // 同名标题不会让引用“猜”到另一个章节。
  const ambiguous = {
    options: [],
    chapters: [
      {id: 'source', title: '来源', body: [{type: 'ref', target: 'ref-target'}]},
      {id: 'ref-target', title: '同名', body: []},
      {id: 'other-same-title', title: '同名', body: []},
    ],
  };
  const resolved = assembleManual(ambiguous, {});
  assert.equal(resolved.references[0].resolvedTarget, 'ref-target');
  assert.equal(resolved.references[0].resolvedNumber, '2');
});

/* -------------------------------------------------------------------------- */
/* 4. fallback 链                                                              */
/* -------------------------------------------------------------------------- */

test('fallback 链：按声明顺序选第一个可见目标，不递归展开候选正文', () => {
  const source = {
    options: ['a', 'b', 'c'],
    chapters: [
      {
        id: 'intro',
        title: '介绍',
        body: [
          {
            type: 'ref',
            target: 'primary',
            fallback: ['second', 'third', 'fourth'],
          },
        ],
      },
      // primary 永远不可见。
      {id: 'primary', title: '主目标', when: 'a && b && c', body: []},
      {id: 'second', title: '第二候选', when: 'a && not b', body: []},
      {
        id: 'third',
        title: '第三候选',
        when: 'a',
        body: [
          // fallback 不递归展开：这个内部引用的存在不改变外层解析。
          {type: 'ref', target: 'fourth', fallback: []},
        ],
      },
      {id: 'fourth', title: '第四候选', body: []},
    ],
  };

  const onlyA = assembleManual(source, {a: true, b: false, c: false});
  assert.equal(onlyA.references[0].resolvedTarget, 'second');
  assert.equal(onlyA.references[0].fallbackIndex, 0);

  // 第一候选不可见、第二候选可见 → 选第二候选（声明顺序第二个，索引 1）。
  const aAndB = assembleManual(source, {a: true, b: true, c: false});
  assert.equal(aAndB.references[0].resolvedTarget, 'third');
  assert.equal(aAndB.references[0].fallbackIndex, 1);

  const all = assembleManual(source, {a: true, b: true, c: true});
  assert.equal(all.references[0].resolvedTarget, 'primary');
  assert.equal(all.references[0].viaFallback, false);

  // 引用文字与编号来自同一份装配结果。
  const intro = all.chapters.find((chapter) => chapter.id === 'intro');
  assert.equal(
    intro.body.find((node) => node.type === 'ref').text,
    '参见 2 主目标'
  );
});

test('fallback：重复候选报告重复位置；全部不可见则未解析并解释隐藏条件', () => {
  const source = {
    options: ['pro', 'beta'],
    chapters: [
      {
        id: 'intro',
        title: '介绍',
        body: [
          {
            type: 'ref',
            target: 'advanced',
            fallback: ['basic', 'basic', 'legacy'],
          },
        ],
      },
      {id: 'basic', title: '操作', when: 'not pro', body: []},
      {id: 'advanced', title: '高级操作', when: 'pro && beta', body: []},
      {id: 'legacy', title: '旧版', when: 'pro && not pro', body: []},
    ],
  };

  const result = assembleManual(source, {pro: true, beta: false});
  const duplicate = result.errors.filter((error) => error.code === 'DUPLICATE_FALLBACK');
  assert.equal(duplicate.length, 1);
  assert.equal(duplicate[0].path, 'source.chapters[0].body[0].fallback[1]');
  assert.equal(duplicate[0].firstPath, 'source.chapters[0].body[0].fallback[0]');
  assert.equal(duplicate[0].firstIndex, 0);
  assert.equal(duplicate[0].index, 1);

  const unresolved = result.errors.find((error) => error.code === 'UNRESOLVED_REFERENCE');
  assert.ok(unresolved);
  assert.equal(unresolved.from, 'intro');
  assert.equal(unresolved.target, 'advanced');
  const candidates = unresolved.hiddenCandidates;
  assert.equal(candidates.find((candidate) => candidate.id === 'basic').condition, 'not pro');
  assert.equal(
    candidates.find((candidate) => candidate.id === 'advanced').condition,
    'pro && beta'
  );
  assert.equal(candidates.find((candidate) => candidate.id === 'legacy').condition, 'pro && not pro');
});

/* -------------------------------------------------------------------------- */
/* 5. 互斥分支                                                                 */
/* -------------------------------------------------------------------------- */

test('互斥分支：两变体各自只看到自己的分支，编号一致但目标不同', () => {
  const source = {
    options: ['pro'],
    chapters: [
      {
        id: 'overview',
        title: '概述',
        body: [{type: 'ref', target: 'detail', fallback: ['basic']}],
      },
      {id: 'basic', title: '基础操作', when: 'not pro', body: []},
      {id: 'detail', title: '详细操作', when: 'pro', body: []},
    ],
  };

  const standard = assembleManual(source, {pro: false});
  const pro = assembleManual(source, {pro: true});

  assert.deepEqual(
    standard.chapters.map((chapter) => chapter.id),
    ['overview', 'basic']
  );
  assert.deepEqual(
    pro.chapters.map((chapter) => chapter.id),
    ['overview', 'detail']
  );
  assert.equal(standard.chapters[1].number, '2');
  assert.equal(pro.chapters[1].number, '2');

  assert.equal(standard.references[0].resolvedTarget, 'basic');
  assert.equal(pro.references[0].resolvedTarget, 'detail');
  assert.equal(standard.references[0].resolvedNumber, '2');
  assert.equal(pro.references[0].resolvedNumber, '2');

  // 互斥分支没有未解析引用，两个变体均可导出。
  assert.deepEqual(codes(standard), []);
  assert.deepEqual(codes(pro), []);
});

test('条件互斥分支：两个同级章节的条件不对称时只显示一个', () => {
  const source = {
    options: ['pro', 'beta'],
    chapters: [
      {id: 'a', title: '仅 pro', when: 'pro && not beta'},
      {id: 'b', title: '仅 beta', when: 'beta && not pro'},
      {id: 'c', title: '都会', when: 'pro || beta'},
    ],
  };
  const proOnly = assembleManual(source, {pro: true, beta: false});
  assert.deepEqual(proOnly.chapters.map((chapter) => chapter.id), ['a', 'c']);
  const betaOnly = assembleManual(source, {pro: false, beta: true});
  assert.deepEqual(betaOnly.chapters.map((chapter) => chapter.id), ['b', 'c']);
  const neither = assembleManual(source, {pro: false, beta: false});
  assert.deepEqual(neither.chapters.map((chapter) => chapter.id), []);
});

/* -------------------------------------------------------------------------- */
/* 6. 配置错误路径                                                             */
/* -------------------------------------------------------------------------- */

test('配置错误：不存在选项、重复 id、章节树环都给出具体路径', () => {
  const unknownOption = assembleManual(
    {options: ['pro'], chapters: [{id: 'a', title: 'A'}]},
    {pro: true, mystery: true}
  );
  const unknown = unknownOption.errors.find((error) => error.code === 'UNKNOWN_OPTION');
  assert.ok(unknown);
  assert.equal(unknown.path, 'options.mystery');
  assert.equal(unknown.option, 'mystery');

  const unknownInCondition = assembleManual(
    {options: ['pro'], chapters: [{id: 'a', title: 'A', when: 'pro && ghost'}]},
    {pro: true}
  );
  const ghost = unknownInCondition.errors.find(
    (error) => error.code === 'UNKNOWN_OPTION_IN_CONDITION'
  );
  assert.ok(ghost);
  assert.equal(ghost.path, 'source.chapters[0].when');
  assert.equal(ghost.option, 'ghost');

  const duplicate = assembleManual(
    {
      options: [],
      chapters: [
        {id: 'a', title: 'A'},
        {id: 'outer', title: 'O', children: [{id: 'a', title: 'A2'}]},
      ],
    },
    {}
  );
  const dupError = duplicate.errors.find(
    (error) => error.code === 'DUPLICATE_CHAPTER_ID'
  );
  assert.ok(dupError);
  assert.equal(dupError.path, 'source.chapters[1].children[0]');
  assert.equal(dupError.firstPath, 'source.chapters[0]');
  assert.equal(dupError.chapterId, 'a');

  const cycleNode = {id: 'cycle-root', title: '环根', children: []};
  cycleNode.children.push({id: 'cycle-child', title: '环子', children: [cycleNode]});
  const cyc = assembleManual(
    {options: [], chapters: [cycleNode]},
    {}
  );
  const cycle = cyc.errors.find((error) => error.code === 'CHAPTER_CYCLE');
  assert.ok(cycle);
  assert.equal(cycle.path, 'source.chapters[0].children[0].children[0]');
  assert.equal(cycle.chapterId, 'cycle-child');
  assert.deepEqual(cycle.cyclePath, ['cycle-root', 'cycle-child', 'cycle-root']);

  // 结构错误使预览失败。
  assert.equal(canPreviewAssembly(cyc), false);
  assert.equal(canPreviewAssembly(unknownOption), false);
});

test('正文互引合法，不被误判为章节树环', () => {
  const source = {
    options: [],
    chapters: [
      {id: 'a', title: 'A', body: [{type: 'ref', target: 'b'}]},
      {id: 'b', title: 'B', body: [{type: 'ref', target: 'a'}]},
    ],
  };
  const result = assembleManual(source, {});
  assert.deepEqual(codes(result), []);
  assert.equal(result.references.length, 2);
  assert.equal(result.references[0].resolvedTarget, 'b');
  assert.equal(result.references[1].resolvedTarget, 'a');
  assert.deepEqual(
    result.chapters.map((chapter) => [chapter.id, chapter.number]),
    [
      ['a', '1'],
      ['b', '2'],
    ]
  );
});

/* -------------------------------------------------------------------------- */
/* 7. 失败旧预览                                                               */
/* -------------------------------------------------------------------------- */

test('失败旧预览：失败装配不替换旧结果，且保留旧结果的源稿版本', () => {
  let side = createPreviewSide(0);
  const goodV1 = assembleManual(fixture.source, fixture.variants[0]);
  side = applyPreviewAttempt(side, {variantIndex: 0, result: goodV1, sourceVersion: 1});
  assert.equal(side.status, PREVIEW_STATUS.OK);
  assert.equal(side.resultVersion, 1);
  assert.equal(side.result.chapters.length, 2);

  // 源稿编辑 → 标记待重新装配，但保留旧内容。
  side = markPreviewStale(side);
  assert.equal(side.status, PREVIEW_STATUS.STALE);
  assert.equal(side.resultVersion, 1);
  assert.equal(side.result.chapters.length, 2);

  // 装配失败的新版本 → 保留旧结果，但记录尝试版本。
  const broken = assembleManual(
    {options: ['pro'], chapters: [{id: 'dup', title: 'A'}, {id: 'dup', title: 'B'}]},
    {}
  );
  assert.equal(canPreviewAssembly(broken), false);
  side = applyPreviewAttempt(side, {variantIndex: 0, result: broken, sourceVersion: 2});
  assert.equal(side.status, PREVIEW_STATUS.FAILED);
  assert.equal(side.attemptedVersion, 2);
  assert.equal(side.failure.sourceVersion, 2);
  // 旧结果整体保留，不拼接新段落。
  assert.equal(side.resultVersion, 1);
  assert.equal(side.result.chapters.length, 2);
  assert.deepEqual(
    side.result.chapters.map((chapter) => chapter.id),
    ['intro', 'basic']
  );

  // 一侧失败不影响另一侧。
  let other = createPreviewSide(1);
  other = applyPreviewAttempt(other, {variantIndex: 1, result: goodV1, sourceVersion: 1});
  assert.equal(other.status, PREVIEW_STATUS.OK);

  // 失败侧无法导出；另一侧版本过期也无法导出。
  const failedBlocker = exportBlocker(side, 2);
  assert.equal(failedBlocker, EXPORT_BLOCK_REASON.VERSION_MISMATCH);
  assert.equal(canExportPreview(side, 2), false);
  assert.equal(exportBlocker(other, 2), EXPORT_BLOCK_REASON.VERSION_MISMATCH);
});

test('失败旧预览：无旧结果时失败侧保持为空，不伪造内容', () => {
  let side = createPreviewSide(0);
  const broken = assembleManual(
    {
      options: [],
      chapters: [{id: 'x', title: 'X', children: [undefined]}],
    },
    {}
  );
  side = applyPreviewAttempt(side, {variantIndex: 0, result: broken, sourceVersion: 4});
  assert.equal(side.status, PREVIEW_STATUS.FAILED);
  assert.equal(side.result, null);
  assert.equal(side.resultVersion, null);
  assert.equal(exportBlocker(side, 4), EXPORT_BLOCK_REASON.NO_SUCCESSFUL_PREVIEW);
});

/* -------------------------------------------------------------------------- */
/* 8. 导出版本限制                                                             */
/* -------------------------------------------------------------------------- */

test('导出版本限制：只允许成功且对应当前源稿版本、无未解析引用的变体', () => {
  // 构造一个含未解析引用的源稿。
  const unresolvedSource = {
    options: ['pro', 'beta'],
    chapters: [
      {
        id: 'intro',
        title: '介绍',
        body: [{type: 'ref', target: 'advanced', fallback: ['basic']}],
      },
      {id: 'basic', title: '基础', when: 'not pro', body: []},
      {id: 'advanced', title: '高级', when: 'pro && beta', body: []},
    ],
  };
  const result = assembleManual(unresolvedSource, {pro: true, beta: false});
  const unresolved = result.references.filter(
    (reference) => reference.resolvedTarget === null
  );
  assert.equal(unresolved.length, 1);
  assert.equal(unresolved[0].hiddenCandidates.length, 2);

  // 候选目标 hidden-by 解释包含具体条件。
  const basicCandidate = unresolved[0].hiddenCandidates.find(
    (candidate) => candidate.id === 'basic'
  );
  assert.equal(basicCandidate.condition, 'not pro');
  assert.equal(basicCandidate.hiddenBy[0].kind, 'condition-false');

  const advancedCandidate = unresolved[0].hiddenCandidates.find(
    (candidate) => candidate.id === 'advanced'
  );
  assert.equal(advancedCandidate.condition, 'pro && beta');
  assert.equal(advancedCandidate.hiddenBy[0].kind, 'condition-false');

  // 预览状态 WARN → 可预览，但导出被未解析引用阻止。
  let side = createPreviewSide(0);
  side = applyPreviewAttempt(side, {variantIndex: 0, result, sourceVersion: 1});
  assert.equal(side.status, PREVIEW_STATUS.WARN);
  assert.equal(
    exportBlocker(side, 1),
    EXPORT_BLOCK_REASON.UNRESOLVED_REFERENCES
  );
  assert.equal(canExportPreview(side, 1), false);

  // 源稿版本不匹配 → 版本限制。
  assert.equal(exportBlocker(side, 2), EXPORT_BLOCK_REASON.VERSION_MISMATCH);

  // 成功的对应版本 → 允许（fixture 两变体都没有未解析引用）。
  const goodV1 = assembleManual(fixture.source, fixture.variants[0]);
  const goodSide = applyPreviewAttempt(createPreviewSide(0), {
    variantIndex: 0,
    result: goodV1,
    sourceVersion: 1,
  });
  assert.equal(exportBlocker(goodSide, 1), EXPORT_BLOCK_REASON.NONE);
  assert.equal(canExportPreview(goodSide, 1), true);

  // 过期变体（结果来自 v1、当前 v2）→ 版本不匹配。
  assert.equal(exportBlocker(goodSide, 2), EXPORT_BLOCK_REASON.VERSION_MISMATCH);

  // 导出 HTML 使用装配结果中的编号与引用文字。
  const html = renderArticleHtml({
    source: fixture.source,
    variant: {name: '标准版', options: fixture.variants[0]},
    result: goodV1,
    sourceVersion: 1,
  });
  assert.match(html, /id="chapter-basic"/);
  assert.match(html, /参见 2 操作/);
  assert.equal(html.includes('<script'), false);
});

/* -------------------------------------------------------------------------- */
/* 9. 反查                                                                     */
/* -------------------------------------------------------------------------- */

test('反查：找出解析到某章的所有引用，并列出直接指向但解析到别处的引用', () => {
  const source = {
    options: ['pro'],
    chapters: [
      {
        id: 'one',
        title: '一',
        body: [{type: 'ref', target: 'target', fallback: ['backup']}],
      },
      {
        id: 'two',
        title: '二',
        body: [{type: 'ref', target: 'target'}],
      },
      {id: 'target', title: '目标', when: 'pro', body: []},
      {id: 'backup', title: '备份', when: 'not pro', body: []},
    ],
  };

  const standard = assembleManual(source, {pro: false});
  const back = findBackReferences(standard, 'backup');
  assert.equal(back.resolved.length, 1);
  assert.equal(back.resolved[0].from, 'one');
  assert.equal(back.resolved[0].viaFallback, true);

  // 直接声明指向 target、但解析失败的引用也记在 target 的“直接指向”里。
  const targetBackStd = findBackReferences(standard, 'target');
  assert.equal(targetBackStd.resolved.length, 0);
  assert.equal(targetBackStd.direct.length, 2);
  assert.deepEqual(
    targetBackStd.direct.map((reference) => reference.from),
    ['one', 'two']
  );

  const pro = assembleManual(source, {pro: true});
  const targetBack = findBackReferences(pro, 'target');
  assert.equal(targetBack.resolved.length, 2);
  assert.equal(targetBack.direct.length, 0);
});

/* -------------------------------------------------------------------------- */
/* 10. 双预览状态机（前端共用模块）                                             */
/* -------------------------------------------------------------------------- */

test('双预览：源稿修改同时标记两侧待装配，单侧失败不影响另一侧', async () => {
  const workbench = await import('../public/workbench.mjs');
  const goodStandard = assembleManual(fixture.source, fixture.variants[0]);
  const goodPro = assembleManual(fixture.source, fixture.variants[1]);

  let state = workbench.createWorkbenchState(1);
  state = workbench.applyAssembly(state, 0, {
    variantIndex: 0,
    result: goodStandard,
    sourceVersion: 1,
  });
  state = workbench.applyAssembly(state, 1, {
    variantIndex: 1,
    result: goodPro,
    sourceVersion: 1,
  });
  assert.equal(state.sides[0].status, PREVIEW_STATUS.OK);
  assert.equal(state.sides[1].status, PREVIEW_STATUS.OK);
  assert.equal(state.sides[0].resultVersion, 1);
  assert.equal(state.sides[1].resultVersion, 1);

  // 源稿编辑 → 两侧都进入待重新装配，但保留各自旧结果。
  state = {...workbench.markAllStale(state), sourceVersion: 2};
  assert.equal(state.sides[0].status, PREVIEW_STATUS.STALE);
  assert.equal(state.sides[1].status, PREVIEW_STATUS.STALE);
  assert.equal(state.sides[0].resultVersion, 1);
  assert.equal(state.sides[1].resultVersion, 1);
  assert.equal(
    workbench.exportSideBlock(state, 0).blocker,
    EXPORT_BLOCK_REASON.STALE
  );

  // 只有 A 侧成功重新装配；B 侧仍显示 v1 的旧预览。
  const newStandard = assembleManual(fixture.source, fixture.variants[0]);
  state = workbench.applyAssembly(state, 0, {
    variantIndex: 0,
    result: newStandard,
    sourceVersion: 2,
  });
  assert.equal(state.sides[0].status, PREVIEW_STATUS.OK);
  assert.equal(state.sides[0].resultVersion, 2);
  assert.equal(state.sides[1].resultVersion, 1);
  assert.equal(workbench.exportSideBlock(state, 0).blocker, EXPORT_BLOCK_REASON.NONE);
  assert.equal(
    workbench.exportSideBlock(state, 1).blocker,
    EXPORT_BLOCK_REASON.STALE
  );

  // A 侧失败：保留 A 侧 v2 成功预览，但状态为失败；B 侧不受影响。
  const broken = assembleManual({options: [], chapters: [{id: 'x', title: 'X', children: [null]}]}, {});
  state = {...state, sourceVersion: 3};
  state = workbench.applyAssembly(state, 0, {
    variantIndex: 0,
    result: broken,
    sourceVersion: 3,
  });
  assert.equal(state.sides[0].status, PREVIEW_STATUS.FAILED);
  assert.equal(state.sides[0].resultVersion, 2);
  assert.equal(state.sides[0].result.chapters.length, 2);
  assert.equal(state.sides[1].resultVersion, 1);
  assert.equal(state.sides[1].result.chapters.length, 2);

  const summary = workbench.sideSummary(state.sides[0]);
  assert.match(summary, /源稿 v2/);
  // 失败侧不再允许导出。
  assert.equal(
    workbench.exportSideBlock(state, 0).blocker,
    EXPORT_BLOCK_REASON.VERSION_MISMATCH
  );
});

test('双预览：反查走当前侧的装配结果', async () => {
  const workbench = await import('../public/workbench.mjs');
  const source = {
    options: ['pro'],
    chapters: [
      {id: 'hub', title: '中心', body: [{type: 'ref', target: 'leaf', fallback: ['other']}]},
      {id: 'leaf', title: '叶子', when: 'pro', body: []},
      {id: 'other', title: '另一个', when: 'not pro', body: []},
    ],
  };
  const standard = assembleManual(source, {pro: false});
  const pro = assembleManual(source, {pro: true});
  let state = workbench.createWorkbenchState(1);
  state = workbench.applyAssembly(state, 0, {variantIndex: 0, result: standard, sourceVersion: 1});
  state = workbench.applyAssembly(state, 1, {variantIndex: 1, result: pro, sourceVersion: 1});

  const left = workbench.backReferencesFor(state, 0, 'other');
  assert.equal(left.resolved.length, 1);
  assert.equal(left.resolved[0].viaFallback, true);
  const right = workbench.backReferencesFor(state, 1, 'leaf');
  assert.equal(right.resolved.length, 1);
  assert.equal(right.resolved[0].viaFallback, false);
  assert.equal(workbench.backReferencesFor(state, 1, 'other').resolved.length, 0);
});

/* -------------------------------------------------------------------------- */
/* 11. 真实 HTTP 往返                                                          */
/* -------------------------------------------------------------------------- */

test('真实 HTTP：保存源稿 → 双预览 → 版本限制 → 反查数据 → 导出', async () => {
  const dir = await mkdtemp(join(tmpdir(), 'manual-http-'));
  const storePath = join(dir, 'workspace.json');
  const server = createServer({storePath, fixturePath: resolveFixturePath()});
  const client = createHttpRoundTrip(server);

  try {
    const state = await client.request('/api/state');
    assert.equal(state.status, 200);
    assert.equal(state.json.sourceVersion, 1);
    assert.equal(state.json.variants.length, 2);

    const previewA = await client.request('/api/preview', {
      method: 'POST',
      body: {variantIndex: 0, sourceVersion: 1},
    });
    assert.equal(previewA.status, 200);
    assert.equal(previewA.json.ok, true);
    assert.equal(previewA.json.sourceVersion, 1);
    assert.deepEqual(
      previewA.json.chapters.map((chapter) => chapter.id),
      ['intro', 'basic']
    );
    assert.equal(previewA.json.references[0].resolvedTarget, 'basic');

    const previewB = await client.request('/api/preview', {
      method: 'POST',
      body: {variantIndex: 1, sourceVersion: 1},
    });
    assert.equal(previewB.status, 200);
    assert.equal(previewB.json.references[0].resolvedTarget, 'advanced');

    // 未重新预览的变体索引（越界）应拒绝。
    const badVariant = await client.request('/api/preview', {
      method: 'POST',
      body: {variantIndex: 9, sourceVersion: 1},
    });
    assert.equal(badVariant.status, 404);

    // 导出成功：变体 A 有当前版本的成功预览。
    const exported = await client.request('/api/export', {
      method: 'POST',
      body: {variantIndex: 0, sourceVersion: 1},
    });
    assert.equal(exported.status, 200);
    assert.match(exported.json.html, /参见 2 操作/);
    assert.equal(exported.json.sourceVersion, 1);

    // 用旧版本号导出 → 409 且原因为版本不符。
    const staleExport = await client.request('/api/export', {
      method: 'POST',
      body: {variantIndex: 0, sourceVersion: 2},
    });
    assert.equal(staleExport.status, 409);
    assert.equal(staleExport.json.reason, EXPORT_BLOCK_REASON.VERSION_MISMATCH);

    // 修改源稿：标题变化、加入未解析引用、加入重复 id。
    const changed = JSON.parse(JSON.stringify(state.json.source));
    changed.options = [...changed.options, 'beta'];
    changed.chapters[0].title = '介绍（改名）';
    changed.chapters.push({
      id: 'broken-ref',
      title: '坏引用',
      when: 'beta',
      body: [{type: 'ref', target: 'ghost'}],
    });
    // 让变体 0 实际打开 beta，使坏引用章节可见且引用不可解析。
    const changedVariants = JSON.parse(JSON.stringify(state.json.variants));
    changedVariants[0].options.beta = true;
    const save = await client.request('/api/source', {
      method: 'POST',
      body: {source: changed, variants: changedVariants},
    });
    assert.equal(save.status, 200);
    assert.equal(save.json.sourceVersion, 2);

    // 旧版本的成功预览记录失效 → 直接导出 v2 被拒绝。
    const beforePreview = await client.request('/api/export', {
      method: 'POST',
      body: {variantIndex: 0, sourceVersion: 2},
    });
    assert.equal(beforePreview.status, 409);
    assert.equal(beforePreview.json.reason, EXPORT_BLOCK_REASON.NO_SUCCESSFUL_PREVIEW);

    // v2 预览：结构成功但含未解析引用 → 可预览、不可导出。
    const previewV2 = await client.request('/api/preview', {
      method: 'POST',
      body: {variantIndex: 0, sourceVersion: 2},
    });
    assert.equal(previewV2.status, 200);
    assert.equal(previewV2.json.ok, true);
    assert.equal(previewV2.json.sourceVersion, 2);
    const unresolved = previewV2.json.references.find(
      (reference) => reference.resolvedTarget === null
    );
    assert.ok(unresolved);
    assert.equal(unresolved.target, 'ghost');
    assert.equal(unresolved.hiddenCandidates[0].exists, false);

    const blockedExport = await client.request('/api/export', {
      method: 'POST',
      body: {variantIndex: 0, sourceVersion: 2},
    });
    assert.equal(blockedExport.status, 409);
    assert.equal(
      blockedExport.json.reason,
      EXPORT_BLOCK_REASON.UNRESOLVED_REFERENCES
    );
    assert.equal(blockedExport.json.unresolvedReferences.length, 1);

    // 同名章节标题变化不影响 id / 引用解析。
    const renamed = previewV2.json.chapters.find((chapter) => chapter.id === 'intro');
    assert.equal(renamed.title, '介绍（改名）');
    assert.equal(renamed.number, '1');

    // 结构破坏（重复 id）→ 预览失败；导出也阻止。
    const dupSource = JSON.parse(JSON.stringify(state.json.source));
    dupSource.options = [...dupSource.options, 'beta'];
    dupSource.chapters.push({id: 'intro', title: '重复 id'});
    const dupSave = await client.request('/api/source', {
      method: 'POST',
      body: {source: dupSource, variants: changedVariants},
    });
    assert.equal(dupSave.status, 200);
    const dupPreview = await client.request('/api/preview', {
      method: 'POST',
      body: {variantIndex: 0, sourceVersion: dupSave.json.sourceVersion},
    });
    assert.equal(dupPreview.json.ok, false);
    const dupError = dupPreview.json.errors.find(
      (error) => error.code === 'DUPLICATE_CHAPTER_ID'
    );
    assert.ok(dupError);
    assert.equal(dupError.firstPath, 'source.chapters[0]');

    const failedExport = await client.request('/api/export', {
      method: 'POST',
      body: {variantIndex: 0, sourceVersion: dupSave.json.sourceVersion},
    });
    assert.equal(failedExport.status, 409);
    assert.equal(failedExport.json.reason, EXPORT_BLOCK_REASON.NO_SUCCESSFUL_PREVIEW);

    // 静态页面可达，且其脚本依赖（含浏览器复用的 src 模块）都能被服务。
    const page = await client.request('/');
    assert.equal(page.status, 200);
    assert.match(page.text, /手册装配工作台/);
    for (const asset of [
      '/app.js',
      '/workbench.mjs',
      '/styles.css',
      '/src/core.mjs',
      '/src/preview.mjs',
    ]) {
      const response = await client.request(asset);
      assert.equal(response.status, 200, `静态资源不可达：${asset}`);
      const expected = asset.endsWith('.css')
        ? 'text/css; charset=utf-8'
        : 'text/javascript; charset=utf-8';
      assert.equal(
        response.headers['content-type'],
        expected,
        `静态资源 Content-Type 不正确：${asset}`
      );
    }
  } finally {
    client.close();
    server.close();
    await rm(dir, {recursive: true, force: true});
  }
});

function resolveFixturePath() {
  return new URL('../fixtures/manual.json', import.meta.url).pathname;
}
