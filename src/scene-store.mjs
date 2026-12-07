// src/scene-store.mjs
// 场景（调试台序列）的本地文件持久化，仅使用 Node 内置模块。
// 每个场景保存为 <dir>/<id>.json；id 做白名单校验，杜绝路径穿越。
import { promises as fs } from 'node:fs';
import path from 'node:path';

const ID_RE = /^[a-z0-9][a-z0-9_-]{0,63}$/i;

export function isValidSceneId(id) {
  return typeof id === 'string' && ID_RE.test(id);
}

function sceneFile(dir, id) {
  return path.join(dir, `${id}.json`);
}

export function createSceneStore(dir) {
  return {
    dir,

    async ensureDir() {
      await fs.mkdir(dir, { recursive: true });
    },

    async list() {
      await this.ensureDir();
      let entries;
      try {
        entries = await fs.readdir(dir, { withFileTypes: true });
      } catch {
        return [];
      }
      const scenes = [];
      for (const ent of entries) {
        if (!ent.isFile() || !ent.name.endsWith('.json')) continue;
        const id = ent.name.slice(0, -'.json'.length);
        try {
          const scene = JSON.parse(await fs.readFile(path.join(dir, ent.name), 'utf8'));
          scenes.push({
            id,
            name: typeof scene.name === 'string' && scene.name.trim() ? scene.name : id,
            updatedAt: scene.updatedAt ?? null,
            stepCount: Array.isArray(scene.steps) ? scene.steps.length : 0,
          });
        } catch {
          // 跳过损坏/非场景 JSON，不影响列表。
        }
      }
      scenes.sort((a, b) => String(b.updatedAt ?? '').localeCompare(String(a.updatedAt ?? '')));
      return scenes;
    },

    async get(id) {
      if (!isValidSceneId(id)) throw new Error(`invalid scene id: ${JSON.stringify(id)}`);
      const raw = await fs.readFile(sceneFile(dir, id), 'utf8');
      return JSON.parse(raw);
    },

    async put(id, scene) {
      if (!isValidSceneId(id)) throw new Error(`invalid scene id: ${JSON.stringify(id)}`);
      await this.ensureDir();
      const now = new Date().toISOString();
      const normalized = {
        format: 'aria-announcer-scene',
        version: 1,
        id,
        name:
          scene && typeof scene.name === 'string' && scene.name.trim()
            ? scene.name.trim()
            : id,
        description: scene && typeof scene.description === 'string' ? scene.description : '',
        steps: scene && Array.isArray(scene.steps) ? scene.steps : [],
        createdAt: scene && typeof scene.createdAt === 'string' ? scene.createdAt : now,
        updatedAt: now,
      };
      // 先写临时文件再 rename，避免读到半截 JSON。
      const tmp = `${sceneFile(dir, id)}.tmp`;
      await fs.writeFile(tmp, JSON.stringify(normalized, null, 2), 'utf8');
      await fs.rename(tmp, sceneFile(dir, id));
      return normalized;
    },

    async remove(id) {
      if (!isValidSceneId(id)) throw new Error(`invalid scene id: ${JSON.stringify(id)}`);
      await fs.rm(sceneFile(dir, id), { force: true });
      return { id, removed: true };
    },
  };
}
