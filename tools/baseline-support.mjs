import assert from 'node:assert/strict';
import i18next from '../src/i18next.js';
const instance = i18next.createInstance();
await instance.init({ lng: 'en', fallbackLng: 'en', initAsync: false, resources: {
 en: { translation: { pages_one:'EN-one', pages_other:'EN-other', pages_ordinal_one:'EN-ordinal-one', line:'L:$t(pages, {"lng":"ar","count":2})|R:$t(pages)' } },
 ar: { translation: { pages_one:'AR-one', pages_two:'AR-two', pages_few:'AR-few', pages_other:'AR-other' } },
 fr: { translation: { marker:'FR' } }
}});
assert.equal(instance.t('pages', {count:1}), 'EN-one');
assert.equal(instance.t('pages', {count:2}), 'EN-other');
assert.equal(instance.t('pages', {count:21, ordinal:true}), 'EN-ordinal-one');
assert.equal(instance.t('pages', {count:3, lng:'ar'}), 'AR-few');
assert.equal(instance.t('pages', {count:0, lng:'fr'}), 'EN-other');
const opts=Object.freeze({count:1});
assert.equal(instance.t('line', opts), 'L:AR-two|R:EN-one');
assert.equal(instance.language, 'en');
assert.equal(instance.getFixedT('ar')('pages', {count:2}), 'AR-two');
assert.equal(instance.exists('pages', {lng:'ar',count:2}), true);
console.log('SCALAR cardinal/ordinal/context-free language fallback OK');
console.log('NEST local scalar/language override; sibling and instance unchanged OK');
console.log('ENTRY getFixedT and exists use production resolution OK');
const en=new Intl.PluralRules('en'), fr=new Intl.PluralRules('fr');
assert.equal(en.select(1), 'one');
assert.equal(en.selectRange(1,1), 'other');
assert.equal(fr.selectRange(0,1), 'one');
assert.equal(en.selectRange(0,1), 'other');
console.log('INTL en scalar(1)=one range(1,1)=other; fr range(0,1)=one en=other');
assert.equal(instance.t('pages', {countRange:[1,1]}), 'pages');
console.log('CURRENT countRange ignored: pages (target feature absent)');
console.log('BASELINE CHECK PASS');
