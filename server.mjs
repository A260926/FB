/**
 * 手册装配工作台服务端。仅使用 Node 内置模块。
 *
 * 状态：
 * - 源稿（source）与产品变体（variants）持久化到 workspace.json；
 * - 每次保存源稿都会递增 sourceVersion；
 * - 预览成功后记录“该变体 + 该源稿版本”的装配成功事实；
 * - 导出要求：变体对应当前源稿版本的成功预览、且重新装配无未解析引用。
 */

import http from 'node:http';
import {readFile, writeFile, mkdir, rename} from 'node:fs/promises';
import {randomUUID} from 'node:crypto';
import {fileURLToPath} from 'node:url';
import path from 'node:path';

import {assembleManual, canPreviewAssembly} from './src/core.mjs';
import {EXPORT_BLOCK_REASON} from './src/preview.mjs';
import {renderArticleHtml} from './src/export.mjs';

const ROOT = fileURLToPath(new URL('.', import.meta.url));
const PUBLIC_DIR = path.join(ROOT, 'public');
const FIXTURE_PATH = path.join(ROOT, 'fixtures', 'manual.json');
const DEFAULT_STORE_PATH = path.join(ROOT, 'workspace.json');

const MAX_BODY_BYTES = 8 * 1024 * 1024;

const MIME = {
  '.html': 'text/html; charset=utf-8',
  '.js': 'text/javascript; charset=utf-8',
  '.mjs': 'text/javascript; charset=utf-8',
  '.css': 'text/css; charset=utf-8',
  '.json': 'application/json; charset=utf-8',
  '.svg': 'image/svg+xml',
  '.ico': 'image/x-icon',
};

function jsonResponse(res, status, payload) {
  const body = JSON.stringify(payload);
  res.writeHead(status, {
    'content-type': 'application/json; charset=utf-8',
    'cache-control': 'no-store',
    'content-length': Buffer.byteLength(body),
  });
  res.end(body);
}

function readBody(req) {
  return new Promise((resolve, reject) => {
    let total = 0;
    const chunks = [];
    req.on('data', (chunk) => {
      total += chunk.length;
      if (total > MAX_BODY_BYTES) {
        reject(Object.assign(new Error('请求体过大'), {statusCode: 413}));
        req.destroy();
        return;
      }
      chunks.push(chunk);
    });
    req.on('end', () => {
      if (total === 0) {
        resolve(null);
        return;
      }
      try {
        resolve(JSON.parse(Buffer.concat(chunks).toString('utf8')));
      } catch (error) {
        reject(Object.assign(new Error(`JSON 解析失败：${error.message}`), {statusCode: 400}));
      }
    });
    req.on('error', reject);
  });
}

/* -------------------------------------------------------------------------- */
/* 工作区持久化                                                                */
/* -------------------------------------------------------------------------- */

function createWorkspaceFromFixture(fixture) {
  return {
    source: fixture.source,
    variants: fixture.variants.map((options, index) => ({
      id: `variant-${index + 1}`,
      name: ['标准版', '专业版'][index] || `变体 ${index + 1}`,
      options,
    })),
    sourceVersion: 1,
    revision: 0,
    successfulPreviews: {},
  };
}

export function createWorkspaceStore({
  storePath = process.env.MANUAL_STORE_PATH || DEFAULT_STORE_PATH,
  fixturePath = FIXTURE_PATH,
} = {}) {
  async function save(workspace) {
    await mkdir(path.dirname(storePath), {recursive: true});
    const temp = `${storePath}.${randomUUID()}.tmp`;
    await writeFile(temp, JSON.stringify(workspace, null, 2), 'utf8');
    await rename(temp, storePath);
  }

  async function load() {
    try {
      const raw = await readFile(storePath, 'utf8');
      const parsed = JSON.parse(raw);
      if (parsed && parsed.source && Array.isArray(parsed.variants)) {
        return {
          source: parsed.source,
          variants: parsed.variants,
          sourceVersion: Number.isInteger(parsed.sourceVersion) ? parsed.sourceVersion : 1,
          revision: Number.isInteger(parsed.revision) ? parsed.revision : 0,
          successfulPreviews:
            parsed.successfulPreviews && typeof parsed.successfulPreviews === 'object'
              ? parsed.successfulPreviews
              : {},
        };
      }
    } catch {
      // 首次启动或存储损坏 → 用 fixture 初始化。
    }
    const fixture = JSON.parse(await readFile(fixturePath, 'utf8'));
    const workspace = createWorkspaceFromFixture(fixture);
    await save(workspace);
    return workspace;
  }

  return {load, save, storePath};
}

/* -------------------------------------------------------------------------- */
/* 校验                                                                        */
/* -------------------------------------------------------------------------- */

function validateVariantIndex(workspace, rawIndex) {
  const index = Number(rawIndex);
  if (!Number.isInteger(index) || index < 0 || index >= workspace.variants.length) {
    const error = new Error(`产品变体索引 “${rawIndex}” 不存在`);
    error.statusCode = 404;
    throw error;
  }
  return index;
}

function sanitizeChapter(raw, depth, errors, pathLabel) {
  if (depth > 50) {
    errors.push({path: pathLabel, message: '章节嵌套过深（超过 50 层）'});
    return null;
  }
  if (!raw || typeof raw !== 'object' || Array.isArray(raw)) {
    errors.push({path: pathLabel, message: '章节节点必须是对象'});
    return null;
  }
  const chapter = {};
  for (const key of ['id', 'title', 'when']) {
    if (raw[key] !== undefined) chapter[key] = raw[key];
  }
  if (raw.body !== undefined) chapter.body = raw.body;
  if (Array.isArray(raw.children)) {
    chapter.children = raw.children
      .map((child, index) =>
        sanitizeChapter(child, depth + 1, errors, `${pathLabel}.children[${index}]`)
      )
      .filter(Boolean);
  }
  return chapter;
}

function sanitizeSource(raw) {
  const errors = [];
  if (!raw || typeof raw !== 'object' || Array.isArray(raw)) {
    return {errors: [{path: 'source', message: 'source 必须是对象'}], source: null};
  }
  if (raw.options !== undefined && !Array.isArray(raw.options)) {
    errors.push({path: 'source.options', message: 'source.options 必须是数组'});
  }
  if (!Array.isArray(raw.chapters)) {
    errors.push({path: 'source.chapters', message: 'source.chapters 必须是数组'});
  }
  const source = {
    options: Array.isArray(raw.options) ? raw.options : [],
    chapters: Array.isArray(raw.chapters)
      ? raw.chapters
          .map((chapter, index) =>
            sanitizeChapter(chapter, 0, errors, `source.chapters[${index}]`)
          )
          .filter(Boolean)
      : [],
  };
  return {errors, source};
}

function sanitizeVariants(raw) {
  if (!Array.isArray(raw) || raw.length === 0) {
    return {error: 'variants 必须是非空数组', variants: null};
  }
  const variants = [];
  for (let index = 0; index < raw.length; index += 1) {
    const variant = raw[index];
    if (!variant || typeof variant !== 'object' || Array.isArray(variant)) {
      return {error: `variants[${index}] 必须是对象`, variants: null};
    }
    const options = variant.options;
    if (!options || typeof options !== 'object' || Array.isArray(options)) {
      return {error: `variants[${index}].options 必须是对象`, variants: null};
    }
    const cleanOptions = {};
    for (const [name, value] of Object.entries(options)) {
      if (typeof value !== 'boolean') {
        return {error: `variants[${index}].options.${name} 必须是布尔值`, variants: null};
      }
      cleanOptions[name] = value;
    }
    variants.push({
      id:
        typeof variant.id === 'string' && variant.id.length > 0
          ? variant.id
          : `variant-${index + 1}`,
      name:
        typeof variant.name === 'string' && variant.name.length > 0
          ? variant.name
          : `变体 ${index + 1}`,
      options: cleanOptions,
    });
  }
  return {error: null, variants};
}

/* -------------------------------------------------------------------------- */
/* 业务                                                                        */
/* -------------------------------------------------------------------------- */

function assemblePreview(workspace, variantIndex) {
  return assembleManual(workspace.source, workspace.variants[variantIndex].options);
}

async function handlePreview(store, body) {
  const workspace = await store.load();
  const variantIndex = validateVariantIndex(workspace, body.variantIndex);
  const requestedSourceVersion = Number.isInteger(body.sourceVersion)
    ? body.sourceVersion
    : workspace.sourceVersion;

  // 预览必须绑定当前源稿版本；请求旧版本时拒绝，避免把新内容标成旧版本。
  if (requestedSourceVersion !== workspace.sourceVersion) {
    const error = new Error(
      `预览请求的源稿版本 ${requestedSourceVersion} 不是当前版本 ${workspace.sourceVersion}`
    );
    error.statusCode = 409;
    error.payload = {
      reason: EXPORT_BLOCK_REASON.VERSION_MISMATCH,
      message: error.message,
      currentSourceVersion: workspace.sourceVersion,
      requestedSourceVersion,
    };
    throw error;
  }

  const result = assemblePreview(workspace, variantIndex);
  const ok = canPreviewAssembly(result);

  if (ok) {
    workspace.successfulPreviews = {
      ...workspace.successfulPreviews,
      [String(variantIndex)]: {
        sourceVersion: workspace.sourceVersion,
        at: Date.now(),
        unresolved: result.references.filter((reference) => reference.resolvedTarget === null)
          .length,
      },
    };
    await store.save(workspace);
  }
  // 失败时不清除已有登记：同一变体+同一源稿版本的装配是确定性的，
  // 若此前登记成功，本次不会失败；若源稿已变化，保存源稿时已整体清空登记。
  // 这样两侧同时指向同一变体时，一侧失败不会误伤另一侧的成功预览。

  return {
    variantIndex,
    variantId: workspace.variants[variantIndex].id,
    variantName: workspace.variants[variantIndex].name,
    // 实际装配总是使用服务端当前源稿；预览绑定这一版本。
    sourceVersion: workspace.sourceVersion,
    requestedSourceVersion,
    versionMatches: requestedSourceVersion === workspace.sourceVersion,
    ok,
    chapters: result.chapters,
    references: result.references,
    errors: result.errors,
  };
}

async function handleExport(store, body) {
  const workspace = await store.load();
  const variantIndex = validateVariantIndex(workspace, body.variantIndex);

  if (!Number.isInteger(body.sourceVersion)) {
    const error = new Error('导出必须携带源稿版本（sourceVersion）');
    error.statusCode = 400;
    throw error;
  }
  if (body.sourceVersion !== workspace.sourceVersion) {
    const error = new Error(
      `导出的源稿版本 ${body.sourceVersion} 不是当前版本 ${workspace.sourceVersion}，已拒绝`
    );
    error.statusCode = 409;
    error.payload = {
      reason: EXPORT_BLOCK_REASON.VERSION_MISMATCH,
      message: error.message,
      currentSourceVersion: workspace.sourceVersion,
      requestedSourceVersion: body.sourceVersion,
    };
    throw error;
  }

  const registered = workspace.successfulPreviews[String(variantIndex)];
  if (!registered || registered.sourceVersion !== workspace.sourceVersion) {
    const error = new Error('该产品变体没有成功且对应当前源稿版本的预览，不能导出');
    error.statusCode = 409;
    error.payload = {
      reason: registered
        ? EXPORT_BLOCK_REASON.VERSION_MISMATCH
        : EXPORT_BLOCK_REASON.NO_SUCCESSFUL_PREVIEW,
      message: error.message,
      currentSourceVersion: workspace.sourceVersion,
      registeredSourceVersion: registered ? registered.sourceVersion : null,
    };
    throw error;
  }

  const result = assemblePreview(workspace, variantIndex);
  if (!canPreviewAssembly(result)) {
    const error = new Error('重新装配失败，导出已阻止');
    error.statusCode = 409;
    error.payload = {
      reason: EXPORT_BLOCK_REASON.ASSEMBLY_FAILED,
      message: error.message,
      errors: result.errors,
      currentSourceVersion: workspace.sourceVersion,
    };
    throw error;
  }
  if (result.references.some((reference) => reference.resolvedTarget === null)) {
    const unresolved = result.references.filter(
      (reference) => reference.resolvedTarget === null
    );
    const error = new Error('存在未解析引用，导出已阻止');
    error.statusCode = 409;
    error.payload = {
      reason: EXPORT_BLOCK_REASON.UNRESOLVED_REFERENCES,
      message: error.message,
      unresolvedReferences: unresolved,
      currentSourceVersion: workspace.sourceVersion,
    };
    throw error;
  }

  const html = renderArticleHtml({
    source: workspace.source,
    variant: workspace.variants[variantIndex],
    result,
    sourceVersion: workspace.sourceVersion,
  });

  return {
    html,
    filename: `${workspace.variants[variantIndex].name}-${workspace.variants[variantIndex].id}.html`,
    sourceVersion: workspace.sourceVersion,
    variantIndex,
    variantName: workspace.variants[variantIndex].name,
  };
}

async function handleSaveSource(store, body) {
  if (!body || typeof body !== 'object') {
    const error = new Error('请求体必须是 JSON 对象');
    error.statusCode = 400;
    throw error;
  }
  const current = await store.load();
  const {source, errors} = sanitizeSource(body.source);
  if (errors.length) {
    const error = new Error('源稿结构非法');
    error.statusCode = 400;
    error.payload = {errors};
    throw error;
  }
  let variants = current.variants;
  if (body.variants !== undefined) {
    const sanitized = sanitizeVariants(body.variants);
    if (sanitized.error) {
      const error = new Error(sanitized.error);
      error.statusCode = 400;
      throw error;
    }
    variants = sanitized.variants;
  }
  // 客户端可显式携带 baseVersion 做乐观并发检查；正式版本永远由服务端递增。
  if (
    Number.isInteger(body.baseVersion) &&
    body.baseVersion !== current.sourceVersion
  ) {
    const error = new Error(
      `源稿已被更新到 v${current.sourceVersion}，请刷新后重试`
    );
    error.statusCode = 409;
    error.payload = {currentSourceVersion: current.sourceVersion};
    throw error;
  }
  const next = {
    source,
    variants,
    sourceVersion: current.sourceVersion + 1,
    revision: current.revision + 1,
    // 源稿版本变化后，旧的预览成功记录全部失效。
    successfulPreviews: {},
  };
  await store.save(next);
  return {
    ok: true,
    sourceVersion: next.sourceVersion,
    revision: next.revision,
    variants: next.variants,
  };
}

/* -------------------------------------------------------------------------- */
/* 静态资源                                                                    */
/* -------------------------------------------------------------------------- */

async function serveStatic(res, pathname) {
  let target = pathname;
  // 浏览器复用 src/ 中的装配与状态模块。
  if (target.startsWith('/src/')) {
    const relative = target.slice('/src/'.length);
    if (!/^(core|preview|export)\.mjs$/.test(relative)) {
      res.writeHead(404, {'content-type': 'text/plain; charset=utf-8'});
      res.end('未找到');
      return;
    }
    const body = await readFile(path.join(ROOT, 'src', relative));
    res.writeHead(200, {
      'content-type': 'text/javascript; charset=utf-8',
      'cache-control': 'no-store',
    });
    res.end(body);
    return;
  }
  if (target === '/') target = '/index.html';
  const relative = target.replace(/^\//, '');
  if (relative.includes('..') || relative.includes('\0')) {
    res.writeHead(400, {'content-type': 'text/plain; charset=utf-8'});
    res.end('非法路径');
    return;
  }
  const absolute = path.join(PUBLIC_DIR, relative);
  if (!absolute.startsWith(PUBLIC_DIR)) {
    res.writeHead(403, {'content-type': 'text/plain; charset=utf-8'});
    res.end('拒绝访问');
    return;
  }
  try {
    const body = await readFile(absolute);
    res.writeHead(200, {
      'content-type': MIME[path.extname(absolute).toLowerCase()] || 'application/octet-stream',
      'cache-control': 'no-store',
    });
    res.end(body);
  } catch (error) {
    if (error.code === 'ENOENT') {
      res.writeHead(404, {'content-type': 'text/plain; charset=utf-8'});
      res.end('未找到');
      return;
    }
    throw error;
  }
}

/* -------------------------------------------------------------------------- */
/* HTTP 入口                                                                   */
/* -------------------------------------------------------------------------- */

function createHandler(store) {
  return async function handleRequest(req, res) {
    const url = new URL(req.url, 'http://localhost');
    const method = req.method || 'GET';

    try {
      if (url.pathname.startsWith('/api/')) {
        if (method === 'GET' && url.pathname === '/api/state') {
          const workspace = await store.load();
          jsonResponse(res, 200, {
            source: workspace.source,
            variants: workspace.variants,
            sourceVersion: workspace.sourceVersion,
            revision: workspace.revision,
          });
          return;
        }

        if (method === 'POST' && url.pathname === '/api/source') {
          jsonResponse(res, 200, await handleSaveSource(store, await readBody(req)));
          return;
        }

        if (method === 'POST' && url.pathname === '/api/preview') {
          jsonResponse(res, 200, await handlePreview(store, (await readBody(req)) || {}));
          return;
        }

        if (method === 'POST' && url.pathname === '/api/export') {
          jsonResponse(res, 200, await handleExport(store, (await readBody(req)) || {}));
          return;
        }

        jsonResponse(res, 404, {error: '未知 API 路径'});
        return;
      }

      if (method === 'GET' || method === 'HEAD') {
        await serveStatic(res, url.pathname);
        return;
      }

      res.writeHead(405, {'content-type': 'text/plain; charset=utf-8', allow: 'GET, POST'});
      res.end('方法不受支持');
    } catch (error) {
      const status = error.statusCode || 500;
      if (status >= 500) console.error('[manual-workbench]', error);
      jsonResponse(res, status, {
        error: error.message || '内部错误',
        ...(error.payload || {}),
      });
    }
  };
}

export function createServer(options = {}) {
  const store = options.store || createWorkspaceStore(options);
  const handler = createHandler(store);
  return http.createServer((req, res) => {
    handler(req, res).catch((error) => {
      console.error('[manual-workbench] 未处理错误', error);
      if (!res.headersSent) {
        res.writeHead(500, {'content-type': 'text/plain; charset=utf-8'});
        res.end('内部错误');
      }
    });
  });
}

const isMain =
  process.argv[1] && path.resolve(process.argv[1]) === fileURLToPath(import.meta.url);
if (isMain) {
  const port = Number(process.env.PORT || 0);
  const server = createServer();
  server.listen(port, '127.0.0.1', () => {
    const address = server.address();
    console.log(`手册装配工作台已启动：http://127.0.0.1:${address.port}`);
  });
}
