import test from 'node:test'
import assert from 'node:assert/strict'
import {
	compile,
	serialize,
	stringify,
	middleware,
	prefixer,
	rulesheet
} from '../index.js'

const css = (input, options) => serialize(compile(input, options), stringify)
const cssClassic = input => css(input)
const cssNesting = input => css(input, {nesting: 'css'})

test('compile without the nesting option keeps the classic output', () => {
	const input = '.card{color:red;&{color:blue;}color:green;}'
	assert.equal(
		cssClassic(input),
		'.card{color:red;color:green;}.card{color:blue;}'
	)
	assert.equal(css(input, {}), cssClassic(input))
	assert.equal(css(input, {nesting: 'classic'}), cssClassic(input))
	assert.equal(
		cssClassic('.card{color:red;@media (min-width:1px){color:blue;}color:green;}'),
		'.card{color:red;color:green;}@media (min-width:1px){.card{color:blue;}}'
	)
})

test('css nesting mode splits declaration segments in source order', () => {
	assert.equal(
		cssNesting('.card{color:red;&{color:blue;}color:green;}'),
		'.card{color:red;}.card{color:blue;}.card{color:green;}'
	)

	const ordered = cssNesting('.card{color:red;&{color:blue;}color:green;}')
	assert.ok(ordered.indexOf('color:red') < ordered.indexOf('color:blue'))
	assert.ok(ordered.indexOf('color:blue') < ordered.indexOf('color:green'))
	// The declarations on both sides of the nested rule must not be merged
	// into one rule emitted before the nested rule.
	assert.equal(ordered.match(/\.card\{/g).length, 3)
})

test('css nesting mode keeps conditional groups in source position', () => {
	assert.equal(
		cssNesting('.card{color:red;@media (min-width:1px){color:blue;}color:green;}'),
		' .card{color:red;}@media (min-width:1px){.card{color:blue;}}.card{color:green;}'.trim()
	)

	const out = cssNesting('.card{color:red;@media (min-width:1px){color:blue;}color:green;}')
	assert.ok(out.indexOf('.card{color:red;}') === 0)
	assert.ok(out.indexOf('@media (min-width:1px)') > out.indexOf('.card{color:red;}'))
	assert.ok(out.lastIndexOf('.card{color:green;}') > out.indexOf('}'))
	// After the group the parent selector is restored for the trailing segment.
	assert.ok(out.endsWith('.card{color:green;}'))
})

test('nested rules inherit the highest specificity of a comma parent list', () => {
	assert.equal(
		cssNesting('.card,#dialog{&{color:blue;}}.card.special{color:purple;}'),
		':is(.card,#dialog){color:blue;}.card.special{color:purple;}'
	)

	const out = cssNesting('.card,#dialog{&{color:blue;}}.card.special{color:purple;}')
	assert.ok(out.indexOf(':is(.card,#dialog)') === 0)
	assert.ok(out.indexOf(':is(.card,#dialog)') < out.indexOf('.card.special'))
})

test('implicit descendant nested rules inherit the parent list max specificity', () => {
	assert.equal(
		cssNesting('.card,#dialog{.icon{color:blue}}.card.special .icon{color:purple;}'),
		':is(.card .icon,#dialog .icon){color:blue;}.card.special .icon{color:purple;}'
	)

	assert.equal(
		cssNesting('.card,.panel{& .icon,&:hover{color:red} .a,.b{color:blue}}'),
		':is(.card .icon,.panel .icon,.card:hover,.panel:hover){color:red;}' +
		':is(.card .a,.panel .a,.card .b,.panel .b){color:blue;}'
	)
})

test('bare declaration segments keep the parent list matching and weight', () => {
	assert.equal(
		cssNesting('.card,#dialog{color:red;@media (min-width:1px){color:green;}}.card.special{color:purple;}'),
		'.card,#dialog{color:red;}' +
		'@media (min-width:1px){.card,#dialog{color:green;}}' +
		'.card.special{color:purple;}'
	)
	// The bare segment must not be rewritten as an boosted &{} rule.
	const out = cssNesting('.card,#dialog{color:red;@media (min-width:1px){color:green;}}')
	assert.ok(out.includes('.card,#dialog{color:red;}'))
	assert.ok(out.includes('@media (min-width:1px){.card,#dialog{color:green;}}'))
	assert.ok(!out.includes(':is('))
})

test('parent ::before/::after selectors survive segmentation', () => {
	const out = cssNesting('.card::before,.dialog::after{color:red;&:hover{color:blue;}}')
	assert.ok(out.includes('.card::before,.dialog::after{color:red;}'))
	assert.ok(out.includes(':is(.card::before:hover,.dialog::after:hover){color:blue;}'))
})

test('multi-level nesting stays ordered and expanded', () => {
	assert.equal(
		cssNesting('.a{.b{.c{color:red;&:hover{color:blue;}}}}'),
		'.a .b .c{color:red;}.a .b .c:hover{color:blue;}'
	)

	assert.equal(
		cssNesting('.card{&{color:red;&:hover{color:blue;}}}'),
		'.card{color:red;}.card:hover{color:blue;}'
	)
})

test('multiple ampersands and nested references inside :is/:where expand consistently', () => {
	assert.equal(
		cssNesting('.card{&:hover,&:focus{color:red;}}'),
		'.card:hover,.card:focus{color:red;}'
	)

	assert.equal(
		cssNesting('.card{&:hover &{color:blue;}}'),
		'.card:hover .card{color:blue;}'
	)

	assert.equal(
		cssNesting('.card{:is(&:hover){color:red} :where(&.x){color:blue}}'),
		':is(.card:hover){color:red;}:where(.card.x){color:blue;}'
	)
})

test('literal ampersands in values and strings are preserved', () => {
	const out = cssNesting('.card{content:"& literal";background:repeating-linear-gradient(0deg,red,&);}')
	assert.ok(out.includes('content:"& literal";'))
	assert.ok(out.includes('background:repeating-linear-gradient(0deg,red,&);'))
	assert.ok(!out.includes('\f'))
})

test('media/supports/container/layer nesting follows the same order', () => {
	assert.equal(
		cssNesting('.card{color:red;@supports (color:red){color:blue}color:green;}'),
		'.card{color:red;}@supports (color:red){.card{color:blue;}}.card{color:green;}'
	)

	assert.equal(
		cssNesting('.card{color:red;@container (width:1px){color:blue}color:green;}'),
		'.card{color:red;}@container (width:1px){.card{color:blue;}}.card{color:green;}'
	)

	assert.equal(
		cssNesting('.card{color:red;@layer a{color:blue}color:green;}'),
		'.card{color:red;}@layer a{.card{color:blue;}}.card{color:green;}'
	)

	assert.equal(
		cssNesting('.card{@media{color:red;@supports(display:grid){color:blue;}}}'),
		'@media{.card{color:red;}@supports(display:grid){.card{color:blue;}}}'
	)
})

test('top-level conditional groups and layered rules keep their structure', () => {
	assert.equal(
		cssNesting('@media (min-width:1px){.card{color:red;&{color:blue;}}}'),
		'@media (min-width:1px){.card{color:red;}.card{color:blue;}}'
	)

	assert.equal(
		cssNesting('@layer base{.card{color:red}} @layer components{.card{color:blue}}'),
		'@layer base{.card{color:red;}}@layer components{.card{color:blue;}}'
	)

	assert.equal(cssNesting('@media{color:red;}'), '@media{color:red;}')
})

test('keyframes percentage frames never receive the component selector', () => {
	assert.equal(
		cssNesting('@keyframes spin{0%{transform:rotate(0)}100%{transform:rotate(360deg)}}'),
		'@keyframes spin{0%{transform:rotate(0);}100%{transform:rotate(360deg);}}'
	)

	assert.equal(
		cssNesting('.card{@keyframes spin{0%{transform:rotate(0)}100%{transform:rotate(360deg)}}'),
		'@keyframes spin{0%{transform:rotate(0);}100%{transform:rotate(360deg);}}'
	)
})

test('middleware([prefixer,stringify,rulesheet]) output equals ordered callback chunks', () => {
	const input = '.card{color:red;&{color:blue;}color:green;}'
	const chunks = []
	const result = serialize(
		compile(input, {nesting: 'css'}),
		middleware([prefixer, stringify, rulesheet(chunk => chunks.push(chunk))])
	)

	assert.equal(chunks.join(''), result)
	assert.deepEqual(chunks, [
		'.card{color:red;}',
		'.card{color:blue;}',
		'.card{color:green;}'
	])
})

test('vendor prefix copies stay inside their source segment', () => {
	const input = '.card{display:flex;&{display:block;}display:grid;}'
	const chunks = []
	const result = serialize(
		compile(input, {nesting: 'css'}),
		middleware([prefixer, stringify, rulesheet(chunk => chunks.push(chunk))])
	)

	assert.equal(chunks.join(''), result)
	assert.equal(chunks.length, 3)
	// The flex prefix copies are part of the first segment and precede the
	// later block/grid override segments.
	assert.ok(chunks[0].includes('-webkit-box'))
	assert.ok(chunks[0].includes('display:flex'))
	assert.ok(!chunks[0].includes('display:grid'))
	assert.equal(chunks[1], '.card{display:block;}')
	assert.ok(chunks[2].includes('-ms-grid'))
	assert.ok(chunks[2].includes('display:grid'))
	assert.ok(result.indexOf('-webkit-box') < result.indexOf('display:block'))
	assert.ok(result.indexOf('display:block') < result.indexOf('display:grid'))
})

test('selector prefix copies still work through the css nesting middleware path', () => {
	const input = '.card{color:red;&::placeholder{color:blue}color:green;}'
	const chunks = []
	const result = serialize(
		compile(input, {nesting: 'css'}),
		middleware([prefixer, stringify, rulesheet(chunk => chunks.push(chunk))])
	)

	assert.equal(chunks.join(''), result)
	assert.ok(result.includes('.card::-webkit-input-placeholder{color:blue;}'))
	assert.ok(result.includes('.card::-moz-placeholder{color:blue;}'))
	assert.ok(result.includes('.card:-ms-input-placeholder{color:blue;}'))
	assert.ok(result.includes('.card::placeholder{color:blue;}'))
	// The plain override segments keep their source order relative to each
	// other and the prefixed placeholder group is produced by the same
	// prefixer/copy machinery as the classic path.
	assert.ok(result.indexOf('.card{color:red;}') < result.indexOf('.card{color:green;}'))
})

test('comments leading a prefixable segment do not disable selector prefixing', () => {
	const input = '.card{&::placeholder{/* note */color:blue;}}'
	const chunks = []
	const result = serialize(
		compile(input, {nesting: 'css'}),
		middleware([prefixer, stringify, rulesheet(chunk => chunks.push(chunk))])
	)

	assert.equal(chunks.join(''), result)
	assert.ok(result.includes('.card::-webkit-input-placeholder{color:blue;}'))
	assert.ok(result.includes('.card::-moz-placeholder{color:blue;}'))
	assert.ok(result.includes('.card:-ms-input-placeholder{color:blue;}'))
	assert.ok(result.includes('.card::placeholder{color:blue;}'))
})

test('prefixer/rulesheet agreement for nested conditional placeholder rules', () => {
	const input = '@supports (display: grid){@media (min-width: 500px){.a::placeholder{color: red;}}}'
	const chunks = []
	const result = serialize(
		compile(input, {nesting: 'css'}),
		middleware([prefixer, stringify, rulesheet(chunk => chunks.push(chunk))])
	)

	assert.equal(chunks.join(''), result)
	assert.equal(chunks.length, 4)
	assert.ok(chunks[0].includes('@supports (display: grid){@media (min-width: 500px){.a::-webkit-input-placeholder'))
	assert.ok(chunks[3].includes('.a::placeholder{color:red;}'))
})

test('alternating classic and css-nesting calls do not share state', () => {
	const inputs = [
		'.card{color:red;&{color:blue;}color:green;}',
		'.card,#dialog{&{color:blue;}}.card.special{color:purple;}',
		'.card{color:red;@media (min-width:1px){color:blue;}color:green;}'
	]

	for (const input of inputs) {
		const classicOnce = cssClassic(input)
		const nestingOnce = cssNesting(input)

		for (let i = 0; i < 5; i++) {
			assert.equal(cssNesting(input), nestingOnce)
			assert.equal(cssClassic(input), classicOnce)
			// Interleave the two modes on the same source repeatedly.
			assert.equal(css(input, {nesting: 'css'}), nestingOnce)
			assert.equal(css(input), classicOnce)
		}
	}
})

test('malformed and edge inputs stay tolerant and never throw in css mode', () => {
	const weird = [
		'',
		'.card',
		'.card{',
		'.card{color:red',
		'{color:red}',
		'&{color:blue}',
		'.card{color:red;@media{',
		'.card{content:"unclosed;}',
		'.a{.b{.c',
		'@media (min-width:1px){',
		'.card,,,{color:red}',
		'.card{color:red;} .x{'
	]

	for (const input of weird) {
		assert.doesNotThrow(() => cssNesting(input))
		assert.equal(typeof cssNesting(input), 'string')
		assert.doesNotThrow(() => cssClassic(input))
	}
})
