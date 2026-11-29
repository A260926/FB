import assert from 'node:assert/strict';
import {registerHooks} from 'node:module';
import {existsSync} from 'node:fs';

registerHooks({
    resolve(specifier, context, nextResolve) {
        if (specifier.startsWith('.') && !specifier.endsWith('.js') && context.parentURL) {
            for (const suffix of ['.js', '/index.js']) {
                const candidate = new URL(specifier + suffix, context.parentURL);
                if (existsSync(candidate)) return nextResolve(candidate.href, context);
            }
        }
        return nextResolve(specifier, context);
    }
});

const {WaveFile} = await import('../index.js');
const wav = new WaveFile();
const left = [11, 22, 33, 44, 55, 66, 77, 88];
const right = [-1, -2, -3, -4, -5, -6, -7, -8];
wav.fromScratch(2, 8000, '16', [left, right]);
wav.setCuePoint({position: 0.5, label: 'bell'});
const parsed = new WaveFile(wav.toBuffer());
assert.equal(parsed.fmt.numChannels, 2);
assert.equal(parsed.data.chunkSize, left.length * 4);
assert.deepEqual(parsed.getSamples().map(channel => Array.from(channel)), [left, right]);
assert.equal(parsed.listCuePoints()[0].label, 'bell');
console.log('wavefile baseline stereo=8 metadata=cue');
