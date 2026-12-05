// 页面入口：浏览器加载本模块后挂载练习板。
import { mountApp } from './app.js';

const root = document.getElementById('app');
if (root) mountApp(root);
