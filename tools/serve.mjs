/** 预览入口：默认 127.0.0.1:8080，可用 PORT 覆盖。 */

import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { startServer } from './static-server.mjs';

const root = path.dirname(path.dirname(fileURLToPath(import.meta.url)));
startServer(root, Number(process.env.PORT || 8080), '偏振光路演示');
