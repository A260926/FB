import {parseTextgrid, serializeTextgrid} from '../lib/index.js';

const recorded = ' 他说 ""到这儿"" ! 再等两秒 ';
const annotations = [
  'File type = "ooTextFile"', 'Object class = "TextGrid"', '', 'xmin = 0', 'xmax = 1',
  'tiers? <exists>', 'size = 1', 'item []:', 'item [1]:', 'class = "TextTier"',
  'name = "片段"', 'xmin = 0', 'xmax = 1', 'points: size = 2', 'points [1]:',
  'number = 0.32', `mark = "${recorded}"`, 'points [2]:', 'number = 0.74',
  'mark = "铃声"', '',
].join('\n');

const imported = parseTextgrid(annotations, true);
console.log('读入标签：', JSON.stringify(imported.tierDict.片段.entryList[0][1]));
console.log('转写原文：', JSON.stringify(' 他说 "到这儿" ! 再等两秒 '));
console.log('重存片段：', serializeTextgrid(imported).split('\n').at(-4));
